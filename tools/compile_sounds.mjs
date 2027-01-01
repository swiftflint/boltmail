#!/usr/bin/env node
// Render a disposable entry point against the local, pinned Ruido sources.
import { execFileSync } from "node:child_process"
import { cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { tmpdir } from "node:os"
import { dirname, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"
import { parseArgs } from "node:util"

const root = fileURLToPath(new URL("../", import.meta.url))
const lib = join(root, "packages/ruido")
const rate = 24000

// Name, theme, source, pitch in semitones, stretch, subtle flag, maximum ms.
// Order defines the IDs consumed by the native output worker.
const cues = [
  ["tap", "glass", "tap", 2, 0.70, 0, 90],
  ["select", "wood", "select", 2, 0.85, 0, 76],
  ["type", "glass", "type", 1, 0.70, 0, 50],
  ["on", "wood", "toggle", 4, 0.85, 0, 86],
  ["off", "wood", "toggle", -1, 0.85, 0, 86],
  ["open", "bolt", "slide", 0, 0.95, 0, 165],
  ["close", "bolt", "slide", -5, 0.80, 0, 150],
  ["panel", "glass", "open", 2, 0.62, 0, 176],
  ["compose", "wood", "open", 5, 0.85, 0, 260],
  ["archive", "bolt", "archive", 0, 1.00, 0, 180],
  ["delete", "bolt", "discard", 0, 1.00, 0, 170],
  ["star", "bolt", "star", 0, 1.00, 0, 210],
  ["attach", "glass", "select", 5, 1.00, 0, 110],
  ["undo", "bolt", "return", 0, 0.95, 0, 180],
  ["account", "glass", "toggle", 5, 1.05, 0, 140],
  ["drop", "bolt", "land", 0, 1.00, 0, 150],
  ["sent", "bolt", "sent", 0, 1.00, 0, 360],
  ["inbox", "bolt", "arrival", 0, 1.00, 0, 580],
  ["event", "bolt", "reminder", 0, 1.00, 0, 560],
  ["notify", "glass", "notify", 2, 0.55, 1, 340],
  ["success", "wood", "success", 5, 0.60, 0, 400],
  ["warning", "synth", "warning", -2, 0.60, 0, 290],
  ["error", "wood", "error", -3, 0.75, 0, 310],
  ["refresh", "bolt", "slide", 5, 0.70, 1, 120],
  ["chat", "glass", "toggle", 7, 0.80, 0, 130],
  ["copy", "wood", "tap", 5, 0.60, 1, 96],
  ["key", "glass", "type", 4, 0.72, 0, 48],
]

function render(work) {
  cpSync(join(lib, "src"), join(work, "src"), { recursive: true })
  cpSync(join(lib, "package.lock"), join(work, "package.lock"))
  const manifest = readFileSync(join(lib, "package.blood"), "utf8")
  writeFileSync(join(work, "package.blood"), manifest.replace('name: "ruido"', 'name: "ruido"\n    entry: "ruido.main"'))
  const source = readFileSync(join(root, "tools/sound_design.blood.in"), "utf8")
  const entries = cues.map(([name, theme, cue, pitch, stretch, soft], i) =>
    '        Audition { name: "' + cue + '", theme: "' + theme + '", pitch: ' + pitch.toFixed(1) +
    ', stretch: ' + stretch.toFixed(2) + ', soft: ' + Boolean(soft) +
    ', seed: ' + (1301 + i) + ', output: "' + name + '.wav" }')
  writeFileSync(join(work, "src/desktop.blood"), source +
    "\npriv struct Audition { name: str, theme: str, pitch: f64, stretch: f64, soft: bool, seed: u32, output: str }\n" +
    "priv fn audition_list() -> Vec<Audition> {\n    [\n" + entries.join("\n") + "\n    ]\n}\n")
  const options = { cwd: work, stdio: "inherit" }
  execFileSync("blood", ["pkg", "fetch"], options)
  execFileSync("blood", ["build", "--release", "--opt", "z", "-o", "studio"], options)
  execFileSync(join(work, process.platform === "win32" ? "studio.exe" : "studio"), [], options)
}

function audio(data) {
  if (data.toString("ascii", 0, 4) !== "RIFF" || data.toString("ascii", 8, 12) !== "WAVE")
    throw new Error("Missing WAV header")
  let valid = false
  for (let i = 12; i + 8 <= data.length;) {
    const tag = data.toString("ascii", i, i + 4)
    const n = data.readUInt32LE(i + 4)
    i += 8
    if (i + n > data.length) break
    if (tag === "fmt ") valid = n >= 16 && data.readUInt16LE(i) === 1 && data.readUInt16LE(i + 2) === 2 &&
      data.readUInt32LE(i + 4) === rate && data.readUInt16LE(i + 14) === 16
    if (valid && tag === "data" && n % 4 === 0) return data.subarray(i, i + n)
    i += n + (n & 1)
  }
  throw new Error("Expected 24 kHz stereo PCM16")
}

// Taper the end before normalizing. A single cue plays at unity through
// the native mixer. Only an overlapping peak needs limiting.
function master(wav, ms) {
  const block = audio(wav).subarray(0, ms * rate / 1000 * 4)
  const end = block.length / 4 - 1
  if (end < 1 || end >= 65535) throw new Error("Invalid clip length")
  const tail = Math.min(384, end / 4)
  let peak = 0
  for (let i = 0; i < block.length; i += 2) {
    const t = Math.min(1, (end - (i >> 2)) / tail)
    const sample = Math.round(block.readInt16LE(i) * t * t * (3 - 2*t))
    peak = Math.max(peak, Math.abs(sample))
    block.writeInt16LE(sample, i)
  }
  if (!peak) throw new Error("Silent cue")
  for (let i = 0; i < block.length; i += 2)
    block.writeInt16LE(Math.round(block.readInt16LE(i) * 32767 / peak), i)
  return block
}

function wave(data) {
  const header = Buffer.alloc(44)
  header.write("RIFF")
  header.writeUInt32LE(36 + data.length, 4)
  header.write("WAVEfmt ", 8)
  header.writeUInt32LE(16, 16)
  header.writeUInt16LE(1, 20)
  header.writeUInt16LE(2, 22)
  header.writeUInt32LE(rate, 24)
  header.writeUInt32LE(rate * 4, 28)
  header.writeUInt16LE(4, 32)
  header.writeUInt16LE(16, 34)
  header.write("data", 36)
  header.writeUInt32LE(data.length, 40)
  return Buffer.concat([header, data])
}

// Git may check text files out with Windows line endings.
const lines = data => data.toString("utf8").replaceAll("\r\n", "\n")
const same = (name, a, b) => name.endsWith(".pcm") ? a.equals(b) : lines(a) === lines(b)

function compile(work, { check, reel }) {
  const id = name => cues.findIndex(cue => cue[0] === name) + 1
  const header = ["// Generated by tools/compile_sounds.mjs from packages/ruido.", "#pragma once",
    "enum { BM_SOUND_RATE = " + rate + ", BM_SOUND_COUNT = " + cues.length + ", BM_SOUND_INBOX = " +
    id("inbox") + ", BM_SOUND_EVENT = " + id("event") + " };",
    "static const struct { uint32_t offset; uint16_t frames; } clips[] = {", "    {0, 0},"]
  const ids = ["namespace boltmail", "", "// Generated by tools/compile_sounds.mjs. Zero stops playback."]
  const bank = []
  let offset = 0
  for (const [name, , , , , , ms] of cues) {
    const block = master(readFileSync(join(work, name + ".wav")), ms)
    header.push("    {" + offset + ", " + (block.length / 4) + "}, // " + name)
    ids.push("priv const CUE_" + name.toUpperCase() + ": i32 = " + id(name))
    offset += block.length
    bank.push(block)
  }
  if (reel) {
    mkdirSync(dirname(resolve(reel)), { recursive: true })
    writeFileSync(reel, wave(Buffer.concat(bank.flatMap(block => [block, Buffer.alloc(rate)]))))
  }
  header.push("};", "enum { BM_AUDIO_CREDITS = " + offset + " };")
  bank.push(Buffer.from("Ruido, original interaction sounds by Ana (@AnaArsonist).\n"), Buffer.from(lines(readFileSync(join(lib, "LICENSE")))))
  const outputs = [
    ["assets/interactions.pcm", Buffer.concat(bank)],
    ["native/sound_bank.h", Buffer.from(header.join("\n") + "\n")],
    ["src/ui/sound_ids.blood", Buffer.from(ids.join("\n") + "\n")],
  ]
  for (const [name, data] of outputs) {
    const path = join(root, name)
    if (!check) writeFileSync(path, data)
    else if (!same(name, readFileSync(path), data)) throw new Error("Regenerate " + name + " with tools/compile_sounds.mjs")
  }
  console.log(cues.length + " stereo cues, " + outputs[0][1].length + " bytes including Ruido credits")
}

const { values } = parseArgs({ options: { check: { type: "boolean" }, reel: { type: "string" } } })
const work = mkdtempSync(join(tmpdir(), "boltmail-studio-"))
try {
  render(work)
  compile(work, values)
} finally {
  rmSync(work, { recursive: true, force: true })
}
