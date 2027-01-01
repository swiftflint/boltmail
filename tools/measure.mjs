#!/usr/bin/env node
// Linux-only measurements on a disposable X server. The helper samples the
// application process, excluding the display server and fixture driver.
import { statSync, writeFileSync } from "node:fs"
import { activity, footprint, limits, rounded } from "./metrics.mjs"
import { setTimeout as wait } from "node:timers/promises"
import { parseArgs } from "node:util"
import { fileURLToPath } from "node:url"
import { Desktop } from "../tests/desktop.mjs"

async function workload(ui, report, { seconds, hz, welcome }) {
  report.phases={}
  let peak=0
  const memory=()=>{
    const m=footprint(ui.app.pid)
    peak=Math.max(peak,m.Rss,m.VmHWM,m.VmRSS)
    return m
  }
  async function phase(name,step,duration=seconds) {
    const first=memory(), samples=[await ui.sample("cpu")], start=performance.now()
    for (let i=0;i<duration*hz;++i) {
      if (step) await step(i)
      const gap=start+1000*(i+1)/hz-performance.now()
      if (gap>0) await wait(gap)
      samples.push(await ui.sample("cpu"))
      if (i%Math.max(1,Math.floor(hz/10))===0) memory()
    }
    const m=memory()
    report.phases[name]={ ...activity(samples), steps:step?duration*hz:0,
      rss_bytes:m.Rss, high_water_bytes:peak, rss_delta_bytes:m.Rss-first.Rss, pss_bytes:m.Pss,
      anonymous_bytes:m.Anonymous, private_bytes:m.Private_Clean+m.Private_Dirty }
  }
  if (welcome) {
    await phase("welcome_motion",null,Math.max(8,seconds))
    await phase("welcome_idle")
    await ui.click(570,516)
    await wait(300)
    await phase("permissions_idle")
    return
  }
  const keys=(...seq)=>i=>ui.xdo("key","--delay","0",seq[i%seq.length])
  await phase("inbox_entry",null,5)
  await phase("inbox_idle")
  await phase("inbox_hover",i=>ui.xdo(...ui.point(523,120+48*(i%3))))
  await phase("inbox_scroll",i=>{
    const button=i%16<8 ? 5 : 4
    return ui.xdo("mousedown",button,"mouseup",button)
  })
  await phase("open_and_close",keys("Return","Escape"))
  await ui.key("Escape","ctrl+2")
  await phase("calendar_views",keys("w","m","a","d"))
  await ui.key("ctrl+1","n","Tab","Tab")
  await phase("typing",keys("t","e","s","t","space"))
  await phase("editor_idle")
}

function quantiles(samples) {
  const values=samples.sort((a,b)=>a-b), n=values.length
  return {p50_ms:rounded((values[Math.floor((n-1)/2)]+values[Math.floor(n/2)])/2),
    p95_ms:values[Math.ceil(.95*n)-1],max_ms:values[n-1]}
}

async function latency(ui, report, options) {
  report.actions={}
  report.samples_per_transition=options.samples
  report.warmup=3
  const cases=[
    ["open_message","Return","1a1a1a","Escape"],
    ["quick_find","Control_L+k","222222","Escape"],
    ["calendar","Control_L+2","1a1a1a","Control_L+1"],
    ["new_message","n","9e9fa0","Escape"],
  ]
  if (report.full_inbox) cases.push(["mail_page","bracketright","413924","bracketleft"])
  for (const [name,forward,color,back] of cases) {
    const open=[], close=[]
    for (let i=0;i<report.warmup+options.samples;++i) {
      const first=await ui.sample("key "+forward+" ffffff "+color)
      const second=await ui.sample("key "+back+" "+color+" ffffff")
      if (i>=report.warmup) { open.push(first); close.push(second) }
    }
    const stats=rows=>({ first:quantiles(rows.map(r=>r[0])),target:quantiles(rows.map(r=>r[1])) })
    report.actions[name]={open:stats(open),close:stats(close)}
  }
}

async function measure(options) {
  const ui=new Desktop({scale:options.scale})
  try {
    const flags=options.welcome ? ["--dark"] : ["--demo","--dark"]
    if (options["full-inbox"]) flags.push("--full-inbox")
    await ui.launch(...flags)
    await ui.sample("cpu")
    const report={ binary_bytes:statSync(ui.exe).size,scale:ui.scale, mode:options.welcome?"welcome":"demo",
      full_inbox:Boolean(options["full-inbox"]) }
    if (options.latency) await latency(ui,report,options)
    else await workload(ui,report,options)
    return report
  } finally { await ui.close() }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const flags = ["welcome","full-inbox","check-budget","latency","sync","details","keyring"]
  const numbers = {scale:[1,1,2],seconds:[5,1,3600],hz:[30,1,120],samples:[80,1,10000],headers:[512,1,512],
    contacts:[0,0,100000],"attachment-kib":[1024,0,25600],"download-kib":[0,0,25600],"html-kib":[0,0,1536]}
  const { values } = parseArgs({options:{
    ...Object.fromEntries(flags.map(k=>[k,{type:"boolean"}])),
    ...Object.fromEntries([...Object.keys(numbers),"https"].map(k=>[k,{type:"string"}])),
  }})
  for (const [k,[fallback,min,max]] of Object.entries(numbers)) {
    const n=Number(values[k]??fallback)
    if (!Number.isInteger(n) || n<min || n>max) throw new Error("Invalid --"+k)
    values[k]=n
  }
  if ([values.sync,values.latency,values.welcome].filter(Boolean).length>1 || values.welcome && values["full-inbox"] ||
      values.latency && values["check-budget"] || values.https && !["system","compact"].includes(values.https))
    throw new Error("Invalid replay options")
  const result = values.sync ? await (await import("./measure-sync.mjs")).replay(values) : await measure(values)
  if (values["check-budget"]) {
    result.budget_violations=limits(result)
    if (result.budget_violations.length) process.exitCode=1
  }
  console.log(JSON.stringify(result,null,2))
}
