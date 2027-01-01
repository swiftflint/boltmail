#!/usr/bin/env node
// The compiler lives outside the checkout so Blood never scans the SDK's examples.
import { createHash } from "node:crypto"
import { execFileSync } from "node:child_process"
import { appendFileSync, createReadStream, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs"
import { dirname, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"

const version = "0.0.30"
const digests = {
  "linux-x86_64": "634709a5df3dcea0b6922ad6d48c426cfe92987f1457c4a13e678ab4915cf1ab",
  "macos-arm64": "302e8fa1c7cdf15822870f8c4577eb7fd1f4796f06beedba6f545f2ac55007ed",
  "windows-x86_64": "cd2afe5aeeb4a63d72cf7800b27bb349a99b069ddbae7592852778dbf9fddbec",
}

// Git Bash puts GNU tar before Windows bsdtar on PATH. Only the latter
// supports ZIP files and understands drive-letter paths such as D:\\a\\_temp.
const systemTar = process.platform === "win32" ? join(process.env.SystemRoot, "System32", "tar.exe") : "tar"

async function validArchive(target, archive) {
  const hash = createHash("sha256")
  for await (const chunk of createReadStream(archive)) hash.update(chunk)
  return hash.digest("hex") === digests[target]
}

export async function unpack(target, archive, dest, tar = systemTar) {
  if (!await validArchive(target, archive)) throw new Error("Incorrect compiler SHA-256 for " + target)
  // Windows supplies bsdtar, which also handles its native ZIP release.
  const list = flags => execFileSync(tar, [flags, archive], { encoding: "utf8", maxBuffer: 8 << 20 })
    .trimEnd().split(/\r?\n/)
  const names = list("-tf"), modes = list("-tvf")
  if (names.length !== modes.length || modes.some(row => !/^[-d]/.test(row)) ||
      names.some(name => name.startsWith("/") || /[\\:]/.test(name) || name.split("/").includes("..")))
    throw new Error("Unexpected compiler archive contents")
  mkdirSync(dest, { mode: 0o700 })
  execFileSync(tar, ["-xf", archive, "-C", dest])
  const binary = join(dest, target === "windows-x86_64" ? "bin/blood.exe" : "blood")
  const store = target === "windows-x86_64" ? "share/blood/std-store" : "std-store"
  if (!existsSync(binary) || !existsSync(join(dest, store, "sysroot.k2"))) throw new Error("Incomplete Blood toolchain")
  return binary
}

async function install(target) {
  const manifest = readFileSync(new URL("../package.blood", import.meta.url), "utf8")
  const pins = [...manifest.matchAll(/^\s*toolchain:\s*"([^"]+)"/gm)]
  if (pins.length !== 1 || pins[0][1] !== version) throw new Error("Update the compiler pin and SHA-256 digests")
  if (!Object.hasOwn(digests, target)) throw new Error("Unsupported platform")
  const folder = mkdtempSync(join(process.env.RUNNER_TEMP, "boltmail-builder-"))
  const file = "blood-" + version + "-" + target + (target === "windows-x86_64" ? ".zip" : ".tar.gz")
  // Share the compressed download only. Always verify its pinned checksum
  // and inventory before extracting into a new private directory.
  const downloads = join(process.env.RUNNER_TEMP, "boltmail-downloads")
  mkdirSync(downloads, { recursive:true, mode:0o700 })
  const archive = join(downloads, file)
  if (existsSync(archive) && !await validArchive(target, archive)) rmSync(archive)
  if (!existsSync(archive)) {
    execFileSync(process.platform === "win32" ? "curl.exe" : "curl", [
      "--proto", "=https", "--proto-redir", "=https", "--fail", "--location", "--silent", "--show-error",
      "--retry", "3", "--max-time", "300", "https://github.com/anomalyco/blood/releases/download/v" + version + "/" + file,
      "-o", archive,
    ], { stdio: "inherit" })
  }
  const binary = await unpack(target, archive, join(folder, "toolchain"))
  execFileSync(binary, ["--version"], { stdio: "inherit" })
  appendFileSync(process.env.GITHUB_PATH, dirname(binary) + "\n")
  appendFileSync(process.env.GITHUB_ENV, "BLOOD_CACHE_DIR=" + join(process.env.RUNNER_TEMP, "boltmail-cache") + "\n")
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) await install(process.argv[2])
