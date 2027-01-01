// Launch the real Linux client on a private X server with synthetic profiles.
import { execFile, execFileSync, spawn } from "node:child_process"
import { once } from "node:events"
import { copyFileSync, existsSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs"
import { tmpdir } from "node:os"
import { join, resolve } from "node:path"
import { fileURLToPath } from "node:url"
import { setTimeout as wait } from "node:timers/promises"
import { createInterface } from "node:readline"
import { promisify } from "node:util"

export const root = fileURLToPath(new URL("../", import.meta.url))
const execute = promisify(execFile)
export const temp = () => mkdtempSync(join(tmpdir(), "boltmail-check-"))
export const remove = path => rmSync(path, { recursive: true, force: true })

export function stageFixture(work) {
  const pkg = join(work, "source")
  const pack = join(work, process.platform === "win32" ? "support.exe" : "support")
  execFileSync("clang++", ["-std=c++17", "tools/build-support.cpp", "-o", pack], { cwd: root })
  execFileSync(pack, ["--stage", pkg], { cwd: root })
  return pkg
}

export function buildFixture(work, { updates, release, https, keyring, microsoft } = {}) {
  const pkg = stageFixture(work)
  const native = name => join(pkg, "native", name)
  let source = readFileSync(join(root, "tests/fake_provider.c"), "utf8")
  if (microsoft) {
    // Only the disposable copy redirects Microsoft origins to loopback.
    // Keep actual Graph auth, batching, parsing and error handling intact.
    if (!/^https:\/\/127\.0\.0\.1:\d+$/.test(microsoft)) throw new Error("Expected loopback")
    const adapter=join(pkg,"src/providers/http.blood")
    const contents=readFileSync(adapter,"utf8")
    const at=contents.indexOf("    let endpoint = secure_endpoint(url)?")
    if(at<0) throw new Error("Missing HTTP fixture boundary")
    writeFileSync(adapter,contents.slice(0,at)+`
    let target = url.replace("https://login.microsoftonline.com", "${microsoft}").replace("https://graph.microsoft.com", "${microsoft}")
    if !target.starts_with("${microsoft}/") { fail WireError { code: 400 } }
    let endpoint = secure_endpoint(target)?`+contents.slice(at+"    let endpoint = secure_endpoint(url)?".length))
  }
  if (https) {
    if (https === "compact") for (const kind of ["http", "fonts", "icons"])
      execFileSync(join(root, "tools/compact-" + kind + ".sh"), [pkg], { cwd: root })
    renameSync(native("https.c"), native("public.c"))
    source = "#define PUBLIC_DISCOVERY_PROBE 1\n" + source
  }
  if (keyring) {
    source = "#define DISPOSABLE_KEYRING 1\n" + source
    renameSync(native("vault.c"), native("keyring_impl.c"))
    copyFileSync(join(root, "tests/measure_vault.c"), native("vault.c"))
  } else writeFileSync(native("vault.c"), "// Simulation provided by fake_provider.c\n")
  if (updates) {
    writeFileSync(join(pkg, "assets/release-public.der"), updates.export({ type: "pkcs1", format: "der" }))
    source = "#define BM_RELEASE_FIXTURE 1\n" + source + "\n" + readFileSync(join(root, "tests/release_fixture.c"))
  }
  writeFileSync(native("https.c"), source)
  const exe = join(work, "test-client")
  const flags = release ? ["--release", "--opt", "z", "--lto", "full"] : ["--dev"]
  execFileSync("blood", ["pkg", "fetch"], { cwd: pkg, timeout: 120000 })
  execFileSync("blood", ["build", ...flags, "-o", exe], { cwd: pkg, timeout: 300000 })
  return exe
}

export class Desktop {
  constructor({ scale = 1, exe, provider, env = {} } = {}) {
    this.home = temp()
    this.exe = resolve(exe ?? process.env.BOLTMAIL_BIN ?? join(root, "dist/Boltmail/boltmail"))
    this.scale = scale
    this.provider = provider
    const base = Object.fromEntries(Object.entries(process.env).filter(([key]) =>
      !/^(BOLTMAIL_|GOOGLE_CLIENT_|PULSE_SERVER|XDG_RUNTIME_DIR|DBUS_SESSION_BUS_ADDRESS)/.test(key)))
    this.env = { ...base, HOME: this.home, BOLTMAIL_HOME: this.home, XDG_CONFIG_HOME: this.home,
      BOLTMAIL_SCALE: String(scale), TZ: "Etc/UTC", PATH: this.home + ":" + base.PATH, ...env }
    // Record loopback requests only. This executable never opens a browser.
    writeFileSync(join(this.home, "xdg-open"), '#!/bin/sh\nprintf "%s" "$1" > "$BOLTMAIL_HOME/sign-in"\n', { mode: 0o700 })
    if (provider) writeFileSync(join(this.home, "desktop-client"), "saved")
  }

  async display() {
    this.x = spawn("Xvfb", ["-displayfd", "3", "-screen", "0", this.scale*1280 + "x" + this.scale*820 + "x24",
      "-nolisten", "tcp", "-noreset"], { env: this.env, stdio: ["ignore", "ignore", "ignore", "pipe"] })
    const [display] = await once(this.x.stdio[3], "data", { signal: AbortSignal.timeout(6000) })
    const n = display.toString().trim()
    if (!/^\d+$/.test(n)) throw new Error("Missing isolated display")
    this.env.DISPLAY = ":" + n
  }

  async launch(...args) {
    if (!this.x) await this.display()
    const stdio = ["ignore", "ignore", "pipe"]
    if (this.provider) stdio.push("pipe", "pipe", "pipe")
    this.error = ""
    this.app = spawn(this.exe, args, { env: { ...this.env, PROVIDER_TEST_FD:"3", PUSH_TEST_FD:"4", IDLE_TEST_FD:"5" }, stdio })
    this.app.stderr.on("data", chunk => { this.error = (this.error + chunk).slice(-1800) })
    if (this.provider) this.provider.attach(this.app)
    this.closed = once(this.app, "exit")
    this.wid = (await this.xdo("search", "--sync", "--onlyvisible", "--name", "^Boltmail$")).split("\n")[0]
    await this.xdo("windowfocus", this.wid)
    await wait(120)
  }

  async xdo(...args) {
    const { stdout } = await execute("xdotool", args.map(String), { env: this.env, timeout: 10000 })
    return stdout.trim()
  }
  point(x,y) { return ["mousemove","--window",this.wid,x*this.scale,y*this.scale] }
  click(x,y,button=1) { return this.xdo(...this.point(x,y), "click", button) }
  key(...keys) { return this.xdo("key", "--clearmodifiers", ...keys) }
  async scroll(x,y,count) {
    await this.xdo(...this.point(x,y), "click", "--repeat", Math.abs(count), "--delay","12",count>0?5:4)
    await wait(150)
  }
  async until(ready, description, ms=7000) {
    const end = performance.now() + ms
    while (performance.now() < end) {
      if (this.provider?.failure) throw this.provider.failure
      if (this.app.exitCode !== null || this.app.signalCode)
        throw new Error("Unexpected desktop exit. " + this.error)
      if (await ready()) return
      await wait(20)
    }
    throw new Error("Timed out waiting for " + description + ". " + this.error)
  }
  async sample(command) {
    if (!this.probe) {
      const meter = join(this.home, "desktop-probe")
      if (!existsSync(meter))
        execFileSync("cc", ["-std=c17", "-O2", join(root,"tools/desktop-probe.c"), "-lX11", "-ldl", "-o", meter])
      this.probe = spawn(meter,[this.wid,String(this.app.pid),String(this.scale)],{env:this.env,stdio:["pipe","pipe","inherit"]})
      this.samples = createInterface({input:this.probe.stdout})[Symbol.asyncIterator]()
    }
    this.probe.stdin.write(command+"\n")
    const {value,done} = await this.samples.next()
    if (done || !/^[0-9]/.test(value)) throw new Error(value ?? "Display helper exited")
    return value.split(" ").map(Number)
  }
  async pixel(x,y) { return (await this.sample("pixel "+x+" "+y))[0] }
  stopProbe() {
    this.probe?.stdin.end()
    this.probe = null
  }

  async authorize(email, microsoft = false) {
    const file = join(this.home,"sign-in")
    await this.until(() => existsSync(file) && readFileSync(file).length, "OAuth form")
    const url = new URL(readFileSync(file,"utf8"))
    rmSync(file)
    const params = url.searchParams
    const redirect = new URL(params.get("redirect_uri"))
    if (url.origin !== (microsoft ? "https://login.microsoftonline.com" : "https://accounts.google.com") || redirect.hostname !== (microsoft ? "localhost" : "127.0.0.1") ||
        redirect.protocol !== "http:" || redirect.pathname !== "/" || !redirect.port ||
        params.get("code_challenge_method") !== "S256" || params.has("client_secret"))
      throw new Error("Unexpected authorization request")
    this.provider.authorization = { email, params }
    if (microsoft) redirect.hostname="127.0.0.1"
    redirect.searchParams.set("state",params.get("state"))
    redirect.searchParams.set("code","fixture-code")
    const response = await fetch(redirect, { redirect: "error", signal: AbortSignal.timeout(5000) })
    if (response.status !== 200) throw new Error("Loopback request failed")
    await response.arrayBuffer()
    await this.until(() => this.provider.seen(email,"/events"), "calendar for " + email)
    await wait(320)
  }

  async quit() {
    this.stopProbe()
    await this.key("ctrl+q")
    const [code] = await this.closed
    if (code !== 0) throw new Error("Failed to close test window")
  }
  async close() {
    this.stopProbe()
    if (this.app && this.app.exitCode === null && !this.app.signalCode) {
      this.app.kill()
      await this.closed
    }
    if (this.x && this.x.exitCode === null && !this.x.signalCode) {
      this.x.kill()
      await once(this.x,"exit")
    }
    remove(this.home)
  }
}
