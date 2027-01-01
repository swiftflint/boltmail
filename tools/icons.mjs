#!/usr/bin/env node
// All rasterization is offline. The native app reads a compact bitmap table.
import { execFileSync } from "node:child_process"
import { mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { tmpdir } from "node:os"
import { basename, join } from "node:path"
import { fileURLToPath } from "node:url"
import { parseArgs } from "node:util"

const root = fileURLToPath(new URL("../", import.meta.url))
const assets = join(root, "assets")
const { values } = parseArgs({ options: {
  check: { type: "boolean" }, app: { type: "boolean" }, atlas: { type: "boolean" },
} })
const work = mkdtempSync(join(tmpdir(), "boltmail-icons-"))
const decode = join(work, "icon-pixels")
function save(name, bytes) {
  const path = join(root, name)
  if (!values.check) writeFileSync(path, bytes)
  else if (!readFileSync(path).equals(Buffer.from(bytes))) throw new Error("Regenerate " + name + " with node tools/icons.mjs")
}

function svg(args, input) {
  return execFileSync("rsvg-convert", args.map(String), { input, maxBuffer: 8 << 20 })
}
const pixels = (png, size) => execFileSync(decode, [String(size)], { input: png })

function appIcons() {
  const icons = new Map()
  for (const n of [16,24,32,48,64,128,256,512,1024]) {
    const inset = n <= 32 ? Math.floor(n / 16) : 0
    const size = n + 2 * inset
    icons.set(n, svg(["-w", size, "-h", size, "--page-width", n, "--page-height", n,
      "--left=" + -inset, "--top=" + -inset, join(assets, "icon.svg")]))
  }
  save("assets/boltmail.png", icons.get(256))
  save("assets/emblem.png", icons.get(256))
  function chunk(name, body) {
    const header = Buffer.alloc(8)
    header.write(name)
    header.writeUInt32BE(body.length + 8, 4)
    return Buffer.concat([header, body])
  }
  const icns = { icp4:16, icp5:32, icp6:64, ic07:128, ic08:256, ic09:512,
    ic10:1024, ic11:32, ic12:64, ic13:256, ic14:512 }
  save("assets/Boltmail.icns", chunk("icns", Buffer.concat(
    Object.entries(icns).map(([name, n]) => chunk(name, icons.get(n))))))
  const sizes = [16,24,32,48,64,128,256]
  const header = Buffer.alloc(6 + 16 * sizes.length)
  header.writeUInt16LE(1, 2)
  header.writeUInt16LE(sizes.length, 4)
  let offset = header.length
  for (const [i, n] of sizes.entries()) {
    const pos = 6 + 16 * i
    header[pos] = header[pos + 1] = n % 256
    header.writeUInt16LE(1, pos + 4)
    header.writeUInt16LE(32, pos + 6)
    header.writeUInt32LE(icons.get(n).length, pos + 8)
    header.writeUInt32LE(offset, pos + 12)
    offset += icons.get(n).length
  }
  save("assets/boltmail.ico", Buffer.concat([header, ...sizes.map(n => icons.get(n))]))

  // X11 expects straight ARGB rather than Cairo's premultiplied bytes.
  const tile = pixels(icons.get(48), 48)
  const argb = Buffer.alloc(tile.length)
  for (let i=0; i<tile.length; i+=4) {
    const a = tile[i+3]
    argb[i] = a
    if (a) for (let j=0; j<3; ++j)
      argb[i+j+1] = Math.min(255, Math.floor((tile[i+2-j]*255 + (a>>1))/a))
  }
  save("assets/boltmail.argb", argb)
  const encoded = svg(["-w", 112, "-h", 112, join(assets, "icon.svg")]).toString("base64")
  save("assets/return-mark.inc", encoded.match(/.{1,96}/g).map(s => '"' + s + '"\n').join(""))
}

const colors = { albertheijn:"#009de0", stripe:"#635bff", amazon:"#18212c", "1password":"#242732", shopify:"#78a032" }
const insets = { arc:0, linkedin:0, amazon:2, spotify:1, google:2, albertheijn:1, "1password":2, vercel:4, figma:2 }

function raster(group, name, size) {
  const inset = group === "senders" ? (insets[name] ?? 3) * size / 24 : 0
  let source = readFileSync(join(assets, group, name + ".svg"), "utf8")
  if (group === "senders" && colors[name])
    source = source.replace("<svg ", '<svg fill="' + colors[name] + '" ')
  // Match the source aspect ratio inside a square tile. Rectangular wordmarks
  // would otherwise be stretched to fill the output dimensions by librsvg.
  if (group === "senders") {
    source = source.replace(/viewBox="([^"]+)"/, (box, value) => {
      const [x,y,w,h] = value.trim().split(/[ ,]+/).map(Number)
      if (!(w>0 && h>0)) throw new Error("Missing viewBox for " + name)
      const side = Math.max(w,h)
      return 'viewBox="' + [x-(side-w)/2,y-(side-h)/2,side,side].join(" ") + '"'
    })
  }
  const png = svg(["-w", size-2*inset, "-h", size-2*inset, "--left", inset, "--top", inset,
    "--page-width", size, "--page-height", size], source)
  const data = pixels(png, size)
  if (!data.some((v, i) => i%4 === 3 && v)) throw new Error(name + " produced no ink")
  return data
}

// Native tags encode either 1–128 literal pixels or 1–64 repeated/clear pixels.
function pack(raw, channels) {
  const n = raw.length / channels, packed = []
  const cell = i => channels === 1 ? raw[i] : raw.readUInt32LE(i * 4)
  let start = 0, i = 0
  function literal() {
    if (i > start) packed.push(i-start-1, ...raw.subarray(start * channels, i * channels))
    start = i
  }
  while (i < n) {
    const pixel = cell(i)
    let run = 1
    while (run < 64 && i+run < n && cell(i+run) === pixel) ++run
    if (run >= (!pixel || channels === 4 ? 2 : 3)) {
      literal()
      packed.push((pixel ? 128 : 192) | (run-1))
      if (pixel) packed.push(...raw.subarray(i*channels, (i+1)*channels))
      i += run
      start = i
    } else if (++i - start === 128) literal()
  }
  literal()
  return packed
}

function buildAtlas() {
  const lines = ["// Generated by tools/icons.mjs. Do not edit.", "#pragma once", '#include "bridge.h"',
    "typedef struct { const char *name; uint8_t size, channels; uint16_t len1, len2; const uint8_t *one, *two; } Bitmap;"]
  const keys = new Map()
  function emit(name, size, channels, scales) {
    if (!/^[\w-]+$/.test(name) || keys.has(name)) throw new Error("Invalid or duplicate glyph " + name)
    const id = "bitmap_" + name.replaceAll("-", "_")
    for (const [i, rgba] of scales.entries()) {
      const raw = channels === 4 ? rgba : rgba.filter((_, n) => n % 4 === 3)
      const bytes = pack(raw, channels)
      if (bytes.length > 65535) throw new Error("Oversized bitmap " + name)
      lines.push("static const uint8_t " + id + "_" + (i+1) + "[] = {")
      for (let j=0; j<bytes.length; j+=32) lines.push("    " + bytes.slice(j,j+32).join(",") + ",")
      lines.push("};")
    }
    keys.set(name, '    {"' + name + '", ' + size + ", " + channels + ", sizeof(" + id + "_1), sizeof(" +
      id + "_2), " + id + "_1, " + id + "_2},")
  }
  // tools/draw_icons.py draws assets/icons. Calendar marks keep their colors.
  for (const group of ["icons", "senders"]) {
    for (const file of readdirSync(join(assets, group)).filter(f => f.endsWith(".svg")).sort()) {
      const name = basename(file, ".svg"), sender = group === "senders"
      const size = sender ? 24 : ["oauth-key", "waveform"].includes(name) ? 20 : 16
      const scales = [1,2].map(n => raster(group, name, n*size))
      emit((sender ? "brand-" : "")+name, size, sender || name.startsWith("cal-") ? 4 : 1, scales)
    }
  }
  lines.push("static const Bitmap bitmaps[] = {", ...[...keys.values()].sort(), "};", "")
  lines.push("static inline const Bitmap *bm_bitmap(SLICE(name)) {",
    "    if (!name_len) return NULL;",
    "    size_t lo = 0, hi = sizeof(bitmaps)/sizeof(*bitmaps);",
    "    while (lo < hi) {",
    "        size_t mid = lo + (hi - lo) / 2;",
    "        const char *key = bitmaps[mid].name;",
    "        size_t n = strlen(key);",
    "        int order = memcmp(key, name, n < name_len ? n : name_len);",
    "        if (!order && n == name_len) return &bitmaps[mid];",
    "        if (order < 0 || (!order && n < name_len)) lo = mid + 1;",
    "        else hi = mid;",
    "    }",
    "    return NULL;",
    "}", "")
  save("native/bitmaps.h", lines.join("\n"))
  console.log(keys.size + " icons at 1× and 2×")
}

try {
  const flags = execFileSync("pkg-config", ["--cflags", "--libs", "cairo"], { encoding: "utf8" }).trim().split(/\s+/)
  execFileSync("cc", ["-std=c17", "-O2", join(root, "tools/icon-pixels.c"), ...flags, "-o", decode])
  if (!values.atlas || values.app) appIcons()
  if (!values.app || values.atlas) buildAtlas()
} finally {
  rmSync(work, { recursive: true, force: true })
}
