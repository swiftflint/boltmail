// An isolated desktop with a local provider, disposable keys and no live mail.
import assert from "node:assert/strict"
import { execFile, execFileSync, spawn } from "node:child_process"
import { promisify } from "node:util"
import { randomBytes } from "node:crypto"
import { once } from "node:events"
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from "node:fs"
import { join } from "node:path"
import { setTimeout as wait } from "node:timers/promises"
import { Desktop, buildFixture, temp, remove } from "../tests/desktop.mjs"
import { Fixture, address } from "../tests/provider.mjs"
import { activity, footprint } from "./metrics.mjs"

export async function isolatedKeyring(env, stop) {
  const dir=mkdtempSync("/tmp/bm-kr-")
  stop.push(()=>remove(dir))
  for (const [key,leaf] of Object.entries({HOME:"home",XDG_DATA_HOME:"data",XDG_CONFIG_HOME:"config",
    XDG_CACHE_HOME:"cache",GNOME_KEYRING_CONTROL:"keyring"})) {
    env[key]=join(dir,leaf)
    mkdirSync(env[key],{mode:0o700})
  }
  env.XDG_RUNTIME_DIR=dir
  const path="unix:path="+dir+"/bus"
  function launch(command,args) {
    const child=spawn(command,args,{env,stdio:["pipe","pipe","inherit"]})
    stop.push(async()=>{
      if (child.exitCode!==null || child.signalCode || !child.pid) return
      const ended=once(child,"exit")
      child.kill()
      const timer=setTimeout(()=>child.kill("SIGKILL"),3000)
      await ended
      clearTimeout(timer)
    })
    return child
  }
  const bus=launch("dbus-daemon",["--session","--nofork","--print-address=1","--address="+path])
  const [line]=await once(bus.stdout,"data",{signal:AbortSignal.timeout(6000)})
  env.DBUS_SESSION_BUS_ADDRESS=line.toString().trim()
  assert.equal(env.DBUS_SESSION_BUS_ADDRESS.split(",")[0],path)
  const daemon=launch("gnome-keyring-daemon",["--foreground","--unlock","--components=secrets",
    "--control-directory="+env.GNOME_KEYRING_CONTROL])
  daemon.stdin.end(randomBytes(24).toString("hex"))
  await promisify(execFile)("gdbus",["wait","--session","--timeout=6","org.freedesktop.secrets"],{env,timeout:8500})
  assert(statSync(join(dir,"bus")).isSocket())
}

async function setupClient(ui) {
  await ui.key("Return")
  const input=JSON.stringify({installed:{client_id:"fixture-test.apps.googleusercontent.com",client_secret:"synthetic"}})
  execFileSync("xclip",["-i","-selection","clipboard"],{env:ui.env,input,stdio:["pipe","ignore","ignore"]})
  await ui.key("ctrl+v","Return")
  await ui.until(()=>existsSync(join(ui.home,"desktop-client")),"desktop client saved")
}

function payload(kb) {
  const bytes=Buffer.alloc(kb*1024)
  for (let i=0;i<bytes.length;++i) bytes[i]=i%256
  return bytes
}

async function exercise(ui, provider, options) {
  const count=options.headers, size=options["attachment-kib"], download=options["download-kib"]
  const file=name=>join(ui.home,name)
  const phases={}, samples=[]
  let peak=0,done=false
  const record=async()=>{
    samples.push(await ui.sample("cpu"))
    const m=footprint(ui.app.pid)
    peak=Math.max(peak,m.Rss,m.VmHWM,m.VmRSS)
  }
  await record()
  const sampler=(async()=>{
    while (!done) {
      await wait(20)
      if (!done) await record()
    }
  })()
  sampler.catch(()=>{}) // Propagate sample errors in finally after stopping the driver.
  async function phase(name) {
    await wait(80)
    if (provider.failure) throw provider.failure
    const m=footprint(ui.app.pid,options.details)
    const [clock,cpu]=samples.at(-1)
    phases[name]={rss_bytes:m.Rss, high_water_bytes:peak,
      elapsed_ms:Math.round((clock-samples[0][0])/100000)/10,
      cpu_ms:Math.round((cpu-samples[0][1])/10000)/100,resident:m.resident}
  }
  function picker(name) {
    writeFileSync(file("zenity"),'#!/bin/sh\nprintf "%s" "$BOLTMAIL_HOME/'+name+'"\n',{mode:0o700})
  }
  try {
    await phase("startup")
    await ui.click(570,395)
    await ui.authorize(address)
    await phase("connected")
    if (provider.contacts) {
      const pages=Math.ceil(provider.contacts/1000)
      await ui.until(()=>readdirSync(ui.home).filter(n=>/^contacts-\d+\.bm$/.test(n)).length===pages+1,
        "saved contact pages",Math.max(12000,pages*6500))
      await phase("contacts")
    }
    if (count>1) {
      provider.history=count-1
      const batches=()=>provider.requests.filter(r=>r.path==="/batch").length
      const before=batches()
      await ui.key("ctrl+r")
      await ui.until(()=>batches()>=before+Math.ceil((count-1)/35),"new mail history",90000)
    }
    await phase("sync")
    await ui.until(()=>existsSync(file("mailbox.bm")) && statSync(file("mailbox.bm")).size>240*count,"encrypted headers",30000)
    await phase("encrypted_cache")
    await ui.key("Return")
    await ui.until(()=>provider.seen(address,"/threads/ta123"),"reader")
    await phase("reader")
    if (download) {
      picker("download.bin")
      writeFileSync(file("download.bin"),"previous")
      await wait(330)
      // The newsletter fixture includes an expanded Highlights section.
      await ui.click(425,provider.html ? 397 : 302)
      await ui.until(()=>statSync(file("download.bin")).size===download*1024,"attachment download",25000)
      assert(readFileSync(file("download.bin")).equals(provider.download))
      assert.equal(statSync(file("download.bin")).mode&0o777,0o600)
      await phase("download_saved")
    }
    await ui.key("Escape","n")
    if (provider.contacts) {
      const last = "person"+(provider.contacts-1)+"@"
      await ui.xdo("type",last)
      await ui.key("Down","Return","shift+Tab","ctrl+a","ctrl+c")
      const recipient=execFileSync("xclip",["-selection","clipboard","-o"],{env:ui.env,encoding:"utf8",timeout:3500})
      assert.equal(recipient,last+"studio.example.test")
      await phase("recipient_search")
    } else await ui.xdo("type","recipient@example.test")
    await ui.key("Tab")
    await ui.xdo("type","Fresh proofs")
    await ui.key("Tab")
    await ui.xdo("type","Ready for review.")
    if (size) {
      picker("proof.bin")
      writeFileSync(file("proof.bin"),payload(size))
      await wait(250)
      await ui.key("ctrl+shift+a")
    }
    await phase("compose")
    await ui.until(()=>existsSync(file("draft.bm")),"draft recovery",15000)
    await phase("recovery_saved")
    await ui.key("ctrl+Return")
    await ui.until(()=>existsSync(file("pending.bm")),"queued mail")
    await phase("queued")
    await ui.key("ctrl+z")
    await ui.until(()=>!existsSync(file("pending.bm")),"undo")
    await ui.key("ctrl+s")
    await ui.until(()=>provider.seen(address,"/messages/d123"),"saved draft",30000)
    if (size) {
      const upload=provider.uploads[0]
      assert(upload?.includes("proof.bin"))
      const encoded=upload.split("proof.bin").at(-1).split("\r\n\r\n")[1].split("\r\n--")[0]
      assert(Buffer.from(encoded,"base64").equals(payload(size)))
    }
    await phase("draft_uploaded")
  } finally {
    done=true
    await sampler
  }
  await ui.quit()
  const helper=file("helper-peak")
  return { mode:"synthetic", headers:count, contacts:provider.contacts, attachment_kib:size, download_kib:download,
    html_kib:provider.html,https:options.https??null, keyring_helper_peak_bytes:existsSync(helper)?
      Math.max(...readFileSync(helper,"utf8").trim().split(/\s+/).map(Number)):null, activity:activity(samples),phases }
}

export async function replay(options) {
  const work=temp()
  const stop=[]
  try {
    const exe=buildFixture(work,{release:true,https:options.https,keyring:options.keyring})
    const provider=new Fixture()
    provider.contacts=options.contacts
    provider.html=options["html-kib"]
    if (options["download-kib"]) provider.download=payload(options["download-kib"])
    const ui=new Desktop({exe,provider,scale:options.scale})
    if (options.keyring) {
      rmSync(join(ui.home,"desktop-client"),{force:true})
      await isolatedKeyring(ui.env,stop)
    }
    stop.push(()=>ui.close())
    await ui.launch("--dark")
    if (options.keyring) await setupClient(ui)
    return await exercise(ui,provider,options)
  } finally {
    for (const cleanup of stop.reverse()) await cleanup()
    remove(work)
  }
}
