import assert from "node:assert/strict"
import { execFileSync } from "node:child_process"
import { generateKeyPairSync } from "node:crypto"
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from "node:fs"
import { join } from "node:path"
import { after, before, test } from "node:test"
import { setTimeout as wait } from "node:timers/promises"
import { Desktop, buildFixture, temp, remove } from "./desktop.mjs"
import { Fixture, address } from "./provider.mjs"
import { signedPacket, targets, projectVersion, zip } from "../tools/release.mjs"

let image, packet, exe
const build=temp()
const target="linux-x86_64"
before(() => {
  const {privateKey,publicKey}=generateKeyPairSync("rsa",{modulusLength:3072})
  exe=buildFixture(build,{updates:publicKey})
  const binary=join(build,"replacement")
  execFileSync("cc",["-x","c","-","-o",binary],{input:[
    "#include <stdlib.h>", "#include <stdio.h>",
    'int main(void) { char path[4096]; snprintf(path,sizeof path,"%s/launched",getenv("BOLTMAIL_TEST_RELEASE"));',
    'FILE *f=fopen(path,"w"); if (!f) return 1; fputs("installed",f); return fclose(f)!=0; }',
  ].join("\n")})
  const data = Buffer.concat([readFileSync(binary),Buffer.alloc(3*1024*1024)])
  image=zip(new Map(targets[target].required.map((name,i)=>["Boltmail/"+name,i?Buffer.from("x"):data])))
  // Keep the synthetic update newer than the actual desktop binary.
  const [major,minor,patch]=projectVersion().split(".").map(Number)
  packet=signedPacket(target,image,`v${major}.${minor}.${patch+1}`,privateKey,publicKey)
})
after(()=>remove(build))

function setup(t, release = false) {
  const work=temp()
  t.after(()=>remove(work))
  const provider=new Fixture()
  const app=join(work,"Boltmail/boltmail")
  mkdirSync(join(work,"Boltmail"))
  copyFileSync(exe,app)
  if (release) {
    writeFileSync(join(work,"Boltmail-"+target+".zip"),image)
    writeFileSync(join(work,"Boltmail-"+target+".update"),packet)
  }
  const ui=new Desktop({exe:app,provider,env:{BOLTMAIL_TEST_RELEASE:work,BOLTMAIL_TEST_DELAY:release?"6":"0"}})
  t.after(()=>ui.close())
  const requests=()=>existsSync(join(work,"requests"))?readFileSync(join(work,"requests"),"utf8").trim().split("\n"):[]
  return {ui,work,provider,requests, pending:join(ui.home,"release.pending"), marker:join(ui.home,"release.install")}
}

async function height(ui) {
  const geometry=await ui.xdo("getwindowgeometry","--shell",ui.wid)
  return Number(geometry.match(/HEIGHT=(\d+)/)[1])/ui.scale
}
async function connect(ui) {
  await ui.click(570,395)
  await ui.authorize(address)
}

test("automatic check, manual check, active accent, download and restart later", async t => {
  const {ui,work,requests,pending,marker}=setup(t,true)
  await ui.launch("--dark")
  await connect(ui)
  const h=await height(ui)
  await ui.key("ctrl+comma")
  await ui.click(846,286)
  await ui.scroll(650,337,14)
  await wait(330)
  await ui.click(943,h-64,3)
  await ui.click(861,h-64)
  await wait(220)
  assert.equal(requests().length,1)
  assert(!existsSync(pending))
  await ui.click(960,h-64)
  await ui.until(()=>requests().length===2,"manual release check")
  await wait(600)
  await ui.click(944,h-64)
  await ui.until(()=>requests().length===3,"download")
  await ui.until(async()=>await ui.pixel(731,h-34)===0x7244e7,"accent-colored partial download")
  assert.notEqual(await ui.pixel(961,h-34),0x7244e7)
  await ui.until(()=>existsSync(pending),"verified download")
  await wait(180)
  assert(!existsSync(marker))
  await ui.click(974,h-64,3)
  await ui.click(882,h-64)
  await ui.until(()=>existsSync(marker),"restart preference")
  assert(!existsSync(join(work,"launched")))
  await ui.quit()
  execFileSync(ui.exe,[],{env:{...ui.env,BOLTMAIL_TEST_OFFLINE:"1"},timeout:8000})
  assert.equal(readFileSync(join(work,"launched"),"utf8"),"installed")
  assert(!existsSync(marker))
})

test("restart from welcome and keep all mailbox credentials out of the release request",async t=>{
  const {ui,work,pending,provider,requests}=setup(t,true)
  await ui.launch("--dark")
  const h=await height(ui)
  await ui.until(()=>requests().length===1,"automatic release check")
  await wait(780)
  await ui.click(698,h-56)
  await ui.until(()=>existsSync(pending),"verified archive")
  await wait(300)
  await ui.click(690,h-56)
  await ui.until(()=>existsSync(join(work,"launched")) || ui.app.exitCode===0,"new binary").catch(error=>{
    if (ui.app.exitCode!==0) throw error
  })
  const [status]=await ui.closed
  assert.equal(status,0)
  assert.equal(readFileSync(join(work,"launched"),"utf8"),"installed")
  assert.equal(requests().length,2)
  assert(!provider.requests.length)
})

test("MCP, demo and version never check for updates",async t=>{
  const {ui,requests,pending}=setup(t,true)
  await ui.launch("--demo","--dark")
  await ui.key("ctrl+comma")
  await ui.quit()
  execFileSync(ui.exe,["--mcp","--demo"],{env:ui.env,input:"",timeout:4000})
  assert.equal(execFileSync(ui.exe,["--version"],{env:ui.env,encoding:"utf8"}).trim(), projectVersion())
  assert.equal(requests().length,0)
  assert(!existsSync(pending))
})

test("the avatar, dot click, mouse drag, horizontal scroll and shortcuts use the same mailbox roster",async t=>{
  const {ui,provider}=setup(t)
  await ui.launch("--dark")
  await connect(ui)
  await ui.click(27,25)
  await wait(240)
  await ui.click(250,73)
  await wait(240)
  await ui.click(570,Math.floor(await height(ui)/2)-66) // Google in the four-provider account sheet
  await ui.authorize("maya@example.test")
  const h=await height(ui)
  const dot=async slot=>await ui.pixel(109+slot*16,h-26)>0xaaaaaa
  const selected=async slot=>{
    await wait(280)
    await ui.until(async()=>await dot(slot) && !(await dot(1-slot)),"selected dot "+slot)
  }
  await selected(1)
  await ui.click(109,h-26)
  await selected(0)
  await ui.click(690,350,7) // A horizontal scroll outside the sidebar must stay local.
  await selected(0)
  await ui.click(110,341,7)
  await selected(1)
  await ui.xdo(...ui.point(125,h-26),"mousedown","1",...ui.point(169,h-25),"mouseup","1")
  await selected(0)
  await ui.key("ctrl+2")
  await selected(1)
  await ui.click(27,25)
  await wait(250)
  await ui.click(128,126)
  await selected(0)
  await ui.key("Escape","ctrl+1")
  await selected(0)
  await ui.key("ctrl+comma")
  await ui.click(27,24)
  await wait(250)
  await ui.click(84,176)
  await selected(1)
  await ui.key("n")
  await ui.xdo("type","review@studio.test")
  await ui.key("Tab")
  await ui.xdo("type","Subject")
  await ui.key("Tab")
  const text="Saved in the second account only."
  await ui.xdo("type",text)
  await ui.key("ctrl+1")
  await selected(0)
  await ui.key("ctrl+2")
  await wait(550)
  await ui.key("ctrl+a","ctrl+c")
  let original=""
  await ui.until(()=>{
    try { original=execFileSync("xclip",["-selection","clipboard","-o"],{env:ui.env,encoding:"utf8",timeout:3500}); return original===text }
    catch { return false }
  },"copied draft text")
  assert(provider.seen(address,"/events") && provider.seen("maya@example.test","/events"))
})

test("retry only the missing contact source after 1325 records with 26 usable addresses", async t=>{
  const {ui,provider}=setup(t)
  let resume=false
  const reply=provider.reply.bind(provider)
  provider.reply=call=>{
    if (call.path==="/v1/people/me/connections") {
      const offset=call.query.pageToken ? 1000 : 0
      const connections=Array.from({length:offset?325:1000},(_,i)=>
        i+offset<26 ? {emailAddresses:[{value:"saved"+i+"@studio.test"}]} : {})
      return [200,{connections,totalItems:1325,nextPageToken:offset?"":"next"}]
    }
    if (call.path==="/v1/otherContacts") {
      assert(!call.query.fields.includes("totalItems") && call.query.fields.includes("totalSize"))
      if (!resume) return [400,{error:{status:"INVALID_ARGUMENT"}}]
      if (!call.query.pageToken) return [200,{totalSize:2,otherContacts:[{emailAddresses:[{value:"saved0@studio.test"}]}],nextPageToken:"other+"}]
      assert.equal(call.query.pageToken,"other+")
      return [200,{totalSize:2,otherContacts:[{names:[{displayName:"Orion"}],emailAddresses:[{value:"orion@studio.test"}]}]}]
    }
    return reply(call)
  }
  await ui.launch("--dark")
  await connect(ui)
  const files=()=>readdirSync(ui.home).filter(file=>file.startsWith("contacts-") && file.endsWith(".bm"))
  await ui.until(()=>files().length===2 && provider.seen(address,"/otherContacts"),"initial partial directory")
  await ui.click(100,(await height(ui))-108)
  resume=true
  await ui.key("Return")
  await ui.until(()=>files().length===4,"saved last contacts page")
  await ui.quit()
  await ui.launch("--dark")
  await wait(550)
  await ui.key("ctrl+n")
  await ui.xdo("type","orion")
  await ui.key("Down","Return","shift+Tab","ctrl+a","ctrl+c")
  let text=""
  await ui.until(()=>{
    try { text=execFileSync("xclip",["-selection","clipboard","-o"],{env:ui.env,encoding:"utf8",timeout:4000}); return text==="orion@studio.test" }
    catch { return false }
  },"copied contact address")
  assert.equal(provider.requests.filter(r=>r.path.endsWith("/connections")).length,2)
  assert.equal(provider.requests.filter(r=>r.path.endsWith("/otherContacts")).length,3)
})

// Repeated presses and a cold restart exercise the user-facing switch as
// well as the mixer: a silent account must never mute a later unmute.
test("sound preference is device-wide and the first click after unmuting is audible", async t=>{
  const {ui}=setup(t)
  const library=execFileSync("clang",["-print-file-name=libasound.so.2"],{encoding:"utf8"}).trim()
  if (!existsSync(library)) return t.skip("No ALSA backend available")
  const raw=join(ui.home,"test-playback.raw")
  const pref=join(ui.home,"interaction-sounds")
  ui.env.ALSA_CONFIG_PATH=join(ui.home,"asound-test.conf")
  writeFileSync(ui.env.ALSA_CONFIG_PATH,'pcm.!default { type file slave.pcm { type null } file "' + raw + '" format raw }\n')
  await ui.launch("--dark")
  await connect(ui)
  const showSetting=async()=>{
    await ui.key("ctrl+comma")
    await ui.scroll(650,337,14)
    await wait(230)
  }
  await showSetting()
  await ui.until(()=>existsSync(raw) && readFileSync(raw).length>0,"initial audio")
  const y=(await height(ui))-201
  await ui.click(998,y)
  await ui.until(()=>existsSync(pref) && readFileSync(pref,"utf8")==="off","mute preference")
  await wait(160)
  const {unlinkSync}=await import("node:fs")
  unlinkSync(raw)
  await ui.key("Escape","ctrl+2","ctrl+1")
  await ui.quit()
  await ui.launch("--dark")
  await wait(300)
  await showSetting()
  assert(!existsSync(raw))
  await ui.click(998,y)
  await ui.until(()=>existsSync(raw) && readFileSync(raw).length>0,"audio after enabling")
  const data = readFileSync(raw)
  let peak=0
  for(let i=0;i<data.length;i+=2) peak=Math.max(peak,Math.abs(data.readInt16LE(i)))
  assert.equal(peak,32767)
})

test("calendar rows show a colored icon when visible and a muted symbol when hidden",async t=>{
  const {ui,requests}=setup(t)
  await ui.launch("--demo","--light","--calendar")
  await wait(280)
  const blue=await ui.pixel(28,348)
  assert((blue & 255) > (blue>>16)+38)
  await ui.click(75,348)
  await ui.xdo(...ui.point(105,64))
  await wait(250)
  const gray=await ui.pixel(28,348)
  assert(Math.abs((gray & 255) - (gray>>16)) < 8)
  await ui.click(75,348)
  await ui.xdo(...ui.point(105,64))
  await wait(250)
  assert.equal(await ui.pixel(28,348),blue)
  assert.equal(requests().length,0)
})

test("event card copies Meet and Cal.com links and submits an RSVP only on explicit selection",async t=>{
  const {ui,provider}=setup(t)
  // Pin both events to Tuesday in this week's grid, independent of the
  // runner's current day, time, time zone and the initial scroll offset.
  const day=new Date()
  day.setUTCDate(day.getUTCDate()+2-day.getUTCDay())
  const slot=time=>({dateTime:day.toISOString().slice(0,10)+"T"+time+":00Z"})
  const interview={
    id:"interview",summary:"Interview with Ana",htmlLink:"https://calendar.google.com/calendar/event?eid=sample",
    etag:'"original"',start:slot("13:00"),end:slot("14:00"),guestsCanModify:true,organizer:{email:"ana@example.test"},
    attendees:[{self:true,email:address,responseStatus:"accepted"},...["Ana","Parker","Jules","Maya"].map((displayName,i)=>({
      displayName,email:displayName.toLowerCase()+"@example.test",responseStatus:i<3?"accepted":"needsAction",
    }))],
    location:"Room 2 · Second floor",description:"Ask about the onboarding project and the move to Oslo.",
    hangoutLink:"https://meet.google.com/abc-defg-hij",
    reminders:{useDefault:false,overrides:[{method:"popup",minutes:10}]},
    attachments:[{fileUrl:"https://drive.google.com/open?id=portfolio",title:"portfolio.pdf",mimeType:"application/pdf"}],
  }
  const booking={
    id:"booked",summary:"15 Min Meeting between Ana and Parker",start:slot("10:00"),end:slot("10:15"),
    htmlLink:"https://calendar.google.com/calendar/event?eid=booked",organizer:{email:"ana@example.test"},
    attendees:[{self:true,email:address,responseStatus:"needsAction"},{email:"ana@example.test",responseStatus:"accepted"}],
    location:"https://app.cal.com/video/fd4Du94JW",
    description:"What: 15 Min Meeting between Ana and Parker\nWhere: https://app.cal.com/video/fd4Du94JW\n\nPlease bring the latest slides.",
  }
  const reply=provider.reply.bind(provider)
  const changes=[]
  provider.reply=call=>{
    if (call.path.endsWith("/events") && call.method==="GET") return [200,{items:[booking,interview]}]
    if (call.path.includes("/events/") && call.method!=="GET") {
      assert.equal(call.method,"PATCH")
      assert(call.path.endsWith("/events/interview"))
      assert.equal(call.etag,interview.etag)
      const update=JSON.parse(call.body)
      changes.push(update)
      interview.attendees[0].responseStatus=update.attendees[0].responseStatus
      return [200,interview]
    }
    return reply(call)
  }
  const clipboard=()=>execFileSync("xclip",["-selection","clipboard","-o"],{env:ui.env,encoding:"utf8",timeout:3500})
  await ui.launch("--light")
  await connect(ui)
  await ui.click(390,25)
  await wait(300)
  await ui.scroll(495,295,-23)
  await ui.scroll(495,295,9)
  await ui.click(600,273)
  await wait(175)
  await ui.click(960,267)
  assert.equal(clipboard(),booking.location)
  await ui.key("Escape")
  await ui.click(595,465)
  await wait(175)
  await ui.click(960,385)
  assert.equal(clipboard(),interview.hangoutLink)
  await ui.click(933,625) // Open, then close, in the same place.
  await ui.click(933,625)
  await ui.key("Return","Down","Escape")
  await ui.click(960,385)
  assert.equal(clipboard(),interview.hangoutLink)
  assert.equal(changes.length,0)
  await ui.key("Return","Down","Down","Return")
  await ui.until(()=>changes.length===1,"tentative reply")
  assert.deepEqual(changes,[{attendeesOmitted:true,attendees:[{email:address,responseStatus:"tentative"}]}])
})

test("cached launch fetches new headers before history and skips finished calendar quarters", async t => {
  const {ui,provider}=setup(t)
  const reply=provider.reply.bind(provider)
  const ranges=[]
  let restart=false, preview=false
  provider.reply=call=>{
    if(call.path.endsWith("/events")){
      const days=(Date.parse(call.query.timeMax)-Date.parse(call.query.timeMin))/86400000
      if(days>85) ranges.push(days)
    }
    if(restart && call.email===address) {
      if(call.path.endsWith("/profile")) return [200,{emailAddress:address,historyId:"202",messagesTotal:2}]
      if(call.path.endsWith("/messages") && call.query.q==="in:inbox")
        return [200,{messages:[{id:"b234"},{id:"a123"}]}]
      if(call.path==="/batch" && call.body.includes("/messages/b234?format=metadata")){
        assert(!call.body.includes("/messages/a123"))
        preview=true
      }
      if(call.path.endsWith("/history")){
        assert(preview,"history catch-up overtook new headers")
        assert.equal(call.query.startHistoryId,"101")
        return [200,{historyId:"202",history:[{messagesAdded:[{message:{id:"b234"}}]}]}]
      }
    }
    return reply(call)
  }
  await ui.launch("--dark")
  await connect(ui)
  const quarters=()=>readdirSync(ui.home,{recursive:true}).filter(f=>/calendar-\d\d\.bm$/.test(f))
  await ui.until(()=>quarters().length===83,"complete archive without a timer per quarter")
  assert.equal(ranges.length,23)
  assert.equal(ranges.filter(days=>days>360).length,20)
  await ui.quit()
  provider.requests.length=0
  restart=true
  await ui.launch("--dark")
  await ui.until(()=>preview && provider.seen(address,"/history") && provider.seen(address,"/events"),"new mail on relaunch",4000)
  assert.equal(ranges.length,23)
})

test("leaving a Gmail account keeps bulk FETCH and calendar requests moving",async t=>{
  const {ui,provider}=setup(t)
  const reply=provider.reply.bind(provider)
  const other="maya@example.test"
  const fetches=[], windows=[]
  provider.reply=async call=>{
    if(call.email===other && call.path.endsWith("/profile"))
      return [200,{emailAddress:other,historyId:"101",messagesTotal:25600}]
    if(call.email===other && call.path.endsWith("/events") &&
       Date.parse(call.query.timeMax)-Date.parse(call.query.timeMin)>85*86400000){
      windows.push(call.query.timeMin)
      await wait(65)
    }
    if(call.kind===11){
      if(call.method==="LIST"){
        assert(Buffer.from(call.token,"base64").toString().startsWith("user="+other+"\x01"))
        return [200,'* LIST (\\All) "/" "All Mail"\r\nB2 OK done\r\n']
      }
      if(call.method==="EXAMINE")return [200,"* 25600 EXISTS\r\n* OK [UIDVALIDITY 9] ready\r\nB3 OK done\r\n"]
      if(call.method==="FETCH"){
        fetches.push(Number(call.body.split(":")[1]))
        await wait(55)
        return [200,"B4 OK done\r\n"]
      }
      if(call.method==="DISCONNECT")return [200,""]
    }
    return reply(call)
  }
  await ui.launch("--dark")
  await connect(ui)
  await ui.click(27,25)
  await wait(240)
  await ui.click(250,73)
  await wait(240)
  await ui.click(570,Math.floor(await height(ui)/2)-66) // Google in the four-provider account sheet
  await ui.authorize(other)
  await ui.until(()=>fetches.length>=2 && windows.length>=2,"bulk and calendar start")
  const before=fetches.at(-1), n=windows.length
  provider.requests.length=0
  await ui.key("ctrl+1")
  await ui.until(()=>provider.seen(address,"/profile"),"switch to first account")
  await ui.until(()=>fetches.at(-1)<before-512 && windows.length>=n+4,"both inactive indexes advancing")
  assert.equal(fetches.filter(high=>high===25600).length,1)
  await ui.key("ctrl+2")
  await ui.until(()=>provider.seen(other,"/profile"),"switch back")
  await ui.until(()=>new Set(windows).size===23,"finish original archive")
  assert(windows.length<=25,"only interrupted ranges may repeat")
})
