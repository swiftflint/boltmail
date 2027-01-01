#!/usr/bin/env node
// Native builds and release signing share the same strict file inventory.
// The publish job reads the artifacts as data and never executes them.
import { execFileSync } from "node:child_process"
import { constants, createHash, createPrivateKey, createPublicKey, sign, verify } from "node:crypto"
import { lstatSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from "node:fs"
import { basename, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"
import { parseArgs } from "node:util"
import { crc32 } from "node:zlib"

const ROOT = fileURLToPath(new URL("../", import.meta.url))
const MAX_APP = 10_000_000
const MAX_ARCHIVE = MAX_APP + 16_384
const PART = "(?:0|[1-9][0-9]{0,5})"
const VERSION = new RegExp("^" + [PART, PART, PART].join("\\.") + "$")
const digest = data => createHash("sha256").update(data).digest("hex")
const read = (root, path) => readFileSync(join(root, path), "utf8")
const fail = message => { throw new Error(message) }

export const targets = {
  "linux-x86_64": {
    root: "Boltmail", required: ["boltmail", "boltmail.desktop", "boltmail.png", "BoltmailSans-OFL.txt",
      "GeistMono-OFL.txt", "FreeType-LICENSE", "curl-LICENSE"],
  },
  "macos-arm64": {
    root: "Boltmail.app",
    required: ["Contents/MacOS/boltmail", "Contents/Info.plist", "Contents/Resources/Boltmail.icns",
      "Contents/Resources/arrival.wav", "Contents/Resources/reminder.wav", "Contents/_CodeSignature/CodeResources"],
    optional: ["Contents/Frameworks/libsodium.dylib", "Contents/Resources/libsodium-LICENSE",
      "Contents/Helpers/BoltmailIntelligence", "Contents/CodeResources"],
  },
  "windows-x86_64": { root: "Boltmail.exe", required: [""] },
}

const executable = new Set(["Boltmail/boltmail", "Boltmail.exe", "Boltmail.app/Contents/MacOS/boltmail",
  "Boltmail.app/Contents/Helpers/BoltmailIntelligence", "Boltmail.app/Contents/Frameworks/libsodium.dylib"])
const asset = (target, ext) => "Boltmail-" + target + "." + ext

function one(source, regex) {
  const values = [...source.matchAll(regex)]
  if (values.length !== 1) fail("Missing or repeated release metadata")
  return values[0][1]
}

// Info.plist is the small XML template committed alongside the app.
function plistValue(xml, key) {
  return one(xml, new RegExp("<key>" + key + "</key>\\s*<string>([^<]+)</string>", "g"))
}

export function projectVersion(root = ROOT) {
  const version = one(read(root, "package.blood"), /^\s*version:\s*"([^"]+)"/gm)
  const desktop = one(read(root, "src/updates.blood"), /^priv const APP_VERSION: str = "([^"]+)"/gm)
  const mac = plistValue(read(root, "packaging/Info.plist"), "CFBundleShortVersionString")
  if (!VERSION.test(version) || desktop !== version || mac !== version)
    fail("The package, desktop and Info.plist must declare the same stable X.Y.Z version")
  return version
}

export function checkTag(tag, version) {
  if (!VERSION.test(version) || (tag !== version && tag !== "v" + version))
    fail("Expected v" + version + " or " + version + " for this build")
}

export function markLatest(version, tags) {
  const parts = version.split(".").map(Number)
  let latest = true
  for (const raw of tags) {
    const tag = raw.trim().replace(/^v/, "")
    if (!VERSION.test(tag)) continue
    const other = tag.split(".").map(Number)
    const order = parts[0] - other[0] || parts[1] - other[1] || parts[2] - other[2]
    if (!order) fail("This version is already published")
    if (order < 0) latest = false
  }
  return latest
}

function checkLayout(target, files, version) {
  if (!Object.hasOwn(targets, target)) fail("Unrecognized desktop target")
  const { root, required, optional = [] } = targets[target]
  const full = name => name ? root + "/" + name : root
  const allowed = new Set([...required, ...optional].map(full))
  if (!required.every(name => files.has(full(name)))) fail("Incomplete release layout")
  let total = 0
  for (const [name, data] of files) {
    total += data.length
    if (!allowed.has(name) || !data.length || total > MAX_APP) fail("Unexpected or oversized release member")
  }
  if (target === "macos-arm64") {
    const plist = files.get(full("Contents/Info.plist")).toString("utf8")
    if (plistValue(plist, "CFBundleShortVersionString") !== version ||
        plistValue(plist, "CFBundleIdentifier") !== "com.boltmail.desktop" ||
        plistValue(plist, "CFBundleExecutable") !== "boltmail") fail("Mac bundle identity or version mismatch")
  }
}

// Emit exactly the ZIP_STORED subset understood by native/release_archive.h.
// DOS timestamps, Unix modes and ordering are fixed across all three hosts.
export function zip(files) {
  const local = [], central = []
  let offset = 0, indexBytes = 0
  for (const name of [...files.keys()].sort()) {
    const data = files.get(name), path = Buffer.from(name)
    const entry = Buffer.alloc(30)
    entry.writeUInt32LE(0x04034b50, 0)
    entry.writeUInt16LE(20, 4)
    entry.writeUInt16LE((46 << 9) | 33, 12) // 2026-01-01
    entry.writeUInt32LE(crc32(data), 14)
    entry.writeUInt32LE(data.length, 18)
    entry.writeUInt32LE(data.length, 22)
    entry.writeUInt16LE(path.length, 26)
    local.push(entry, path, data)
    const record = Buffer.alloc(46)
    record.writeUInt32LE(0x02014b50, 0)
    record.writeUInt16LE(0x0314, 4)
    entry.copy(record, 6, 4)
    record.writeUInt16LE(executable.has(name) ? 0o100755 : 0o100644, 40)
    record.writeUInt32LE(offset, 42)
    central.push(record, path)
    offset += entry.length + path.length + data.length
    indexBytes += record.length + path.length
  }
  const end = Buffer.alloc(22)
  end.writeUInt32LE(0x06054b50, 0)
  end.writeUInt16LE(files.size, 8)
  end.writeUInt16LE(files.size, 10)
  end.writeUInt32LE(indexBytes, 12)
  end.writeUInt32LE(offset, 16)
  return Buffer.concat([...local, ...central, end])
}

export function verifyArchive(target, bytes, version) {
  if (!bytes.length || bytes.length > MAX_ARCHIVE) fail("Invalid archive size")
  const files = new Map()
  let at = 0
  while (at + 30 <= bytes.length && bytes.readUInt32LE(at) === 0x04034b50) {
    const length = bytes.readUInt32LE(at + 18), width = bytes.readUInt16LE(at + 26)
    at += 30
    if (files.size >= 10 || width >= 160 || !length || at + width + length > bytes.length)
      fail("Invalid archive entry")
    const name = bytes.toString("utf8", at, at + width)
    if (files.has(name)) fail("Duplicate member")
    at += width
    files.set(name, bytes.subarray(at, at + length))
    at += length
  }
  checkLayout(target, files, version)
  // Reconstruct from the approved names and bytes. This checks both sets
  // of headers, CRCs, offsets, Unix modes and absence of trailing data.
  if (!bytes.equals(zip(files))) fail("Noncanonical or damaged archive")
  return files
}

export function packageApp(target, out, version, root = ROOT) {
  if (!Object.hasOwn(targets, target)) fail("Choose a supported target")
  const files = new Map()
  let total = 0
  function collect(name) {
    const file = join(root, "dist", name)
    const info = lstatSync(file)
    if (info.isDirectory()) {
      for (const item of readdirSync(file)) collect(name + "/" + item)
    } else {
      total += info.size
      if (!info.isFile() || !info.size || total > MAX_APP) fail("Invalid package member or bundle size")
      files.set(name, readFileSync(file))
    }
  }
  collect(targets[target].root)
  checkLayout(target, files, version)
  const data = zip(files)
  verifyArchive(target, data, version)
  mkdirSync(out, { recursive: true })
  writeFileSync(join(out, asset(target, "zip")), data)
  return total
}

export function descriptor(target, data, tag) {
  const text = ["BM1", tag, target, String(data.length), digest(data), ""].join("\n")
  if (text.length >= 128) fail("Oversized descriptor")
  const payload = Buffer.alloc(128)
  payload.write(text, "ascii")
  return payload
}

export function signedPacket(target, data, tag, privateKey, publicKey) {
  const version = tag.replace(/^v/, "")
  checkTag(tag, version)
  const files = verifyArchive(target, data, version)
  // The initial Mac build has a resource signature. Only the notarized
  // archive also carries the stapled ticket outside _CodeSignature.
  if (target === "macos-arm64" && !files.has("Boltmail.app/Contents/CodeResources"))
    fail("Missing stapled notarization ticket in macOS package")
  const packet = descriptor(target, data, tag)
  const padding = constants.RSA_PKCS1_PADDING
  const signature = sign("sha256", packet, { key: privateKey, padding })
  if (signature.length !== 384 || !verify("sha256", packet, { key: publicKey, padding }, signature))
    fail("The release signer does not match the application")
  return Buffer.concat([packet, signature])
}

function readArchive(path) {
  const info = lstatSync(path)
  if (!info.isFile() || !info.size || info.size > MAX_ARCHIVE) fail("Invalid archive")
  return readFileSync(path)
}

export function signRelease(out, tag, privateKey, publicKey) {
  // The Mac installer has its own Developer ID signature. Its digest belongs
  // in the public checksums, while update manifests continue to bind ZIPs.
  const installer = asset("macos-arm64", "dmg")
  const checksums = [digest(readArchive(join(out, installer))) + "  " + installer]
  const packets = new Map()
  for (const target of Object.keys(targets)) {
    const archive = asset(target, "zip"), manifest = asset(target, "update")
    const data = readArchive(join(out, archive))
    const packet = signedPacket(target, data, tag, privateKey, publicKey)
    packets.set(manifest, packet)
    checksums.push(digest(data) + "  " + archive, digest(packet) + "  " + manifest)
  }
  for (const [name, packet] of packets) writeFileSync(join(out, name), packet)
  writeFileSync(join(out, "SHA256SUMS.txt"), checksums.join("\n") + "\n")
}

function main() {
  const { values, positionals } = parseArgs({ allowPositionals: true, options: {
    tag: { type: "string" }, target: { type: "string" }, out: { type: "string" },
  } })
  const { tag, target } = values
  const out = resolve(values.out ?? join(ROOT, "build/releases"))
  const version = projectVersion()
  checkTag(tag, version)
  if (positionals.length !== 1) fail("Choose validate, latest, verify, pack or sign")
  switch (positionals[0]) {
    case "validate": break
    case "latest":
      console.log("BOLTMAIL_LATEST=" + markLatest(version, readFileSync(0, "utf8").split("\n")))
      return
    case "verify":
      if (!Object.hasOwn(targets, target)) fail("Choose a supported target")
      verifyArchive(target, readArchive(join(out, asset(target, "zip"))), version)
      break
    case "pack": {
      if (!Object.hasOwn(targets, target)) fail("Choose a supported target")
      const { root, required } = targets[target]
      const path = join(ROOT, "dist", root, required[0])
      if (lstatSync(path).isSymbolicLink() || lstatSync(join(ROOT, "dist", root)).isSymbolicLink())
        fail("Unexpected executable link")
      const actual = execFileSync(path, ["--version"], { encoding: "utf8", timeout: 15_000 }).trim()
      if (actual !== version) fail("Version mismatch in " + basename(path))
      console.log("Packaged " + target + " (" + packageApp(target, out, version) + " bytes)")
      break
    }
    case "sign": {
      // Only the publish step has the key. It never needs a temporary key file.
      const secret = process.env.BOLTMAIL_UPDATE_SIGNING_KEY
      delete process.env.BOLTMAIL_UPDATE_SIGNING_KEY
      if (!secret) fail("Missing BOLTMAIL_UPDATE_SIGNING_KEY")
      const publicKey = createPublicKey({ format: "der", type: "pkcs1", key: readFileSync(join(ROOT, "assets/release-public.der")) })
      signRelease(out, tag, createPrivateKey(secret), publicKey)
      break
    }
    default: fail("Unknown release command")
  }
  console.log("Verified Boltmail " + version + " for " + tag)
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  try { main() } catch (error) { console.error(error.message); process.exitCode = 1 }
}
