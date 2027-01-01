// Real desktop, encrypted profiles and TLS mail servers, with disposable
// credentials. The OAuth fixture cannot reach either public provider.
import { test } from "node:test"
import assert from "node:assert/strict"
import { createServer } from "node:tls"
import { createServer as httpsServer } from "node:https"
import { once } from "node:events"
import { readFileSync, mkdirSync } from "node:fs"
import { join } from "node:path"
import { execFileSync } from "node:child_process"
import { setTimeout as wait } from "node:timers/promises"
import { Desktop, buildFixture, temp, remove } from "./desktop.mjs"
import { Fixture, address } from "./provider.mjs"

class Mixed extends Fixture {
  seen(email,suffix){return super.seen(email,suffix)||this.msEvents && email==="maya@example.test" && suffix==="/events"}
  marks = []
  graphYears = new Set()
  davYears = new Set()
  message(email,id,full){
    const row=super.message(email,id,full)
    const microsoft=email==="maya@example.test"
    const name=microsoft?"Noah Park":"Elena Rossi"
    row.payload.headers[0].value=name+" <hello@studio.test>"
    row.payload.headers[2].value=microsoft?"Revised calendar for April":"Your first week at Studio"
    return row
  }
  reply(call){
    assert(call.kind<12||call.kind>15,"provider adapters must bypass the Google client")
    if(call.path.endsWith("/batchModify")){
      this.marks.push([call.email, JSON.parse(call.body)])
      if(this.holdRead) return this.holdRead.then(()=>[204,""])
      return [204,""]
    }
    return super.reply(call)
  }
}

async function serve(t,credentials,kind,log){
  const sockets = new Set()
  const server=createServer(credentials,socket=>{
    sockets.add(socket)
    socket.on("close",()=>sockets.delete(socket))
    socket.on("error",()=>{})
    const reply=s=>socket.write(s+"\r\n")
    const ok=()=>reply("A OK completed")
    const imap=kind==="imap"
    reply(imap?"* OK Test IMAP":"220 example.test ESMTP")
    let pending="",data=false
    socket.on("data",chunk=>{
      pending+=chunk
      for(;;){
        const at=pending.indexOf("\r\n")
        if(at<0)break
        const line=pending.slice(0,at)
        pending=pending.slice(at+2)
        if (data){
          if (line==="."){data=false;log.push("ACCEPTED");reply("250 Queued")}
          else if(line.startsWith("To: ")||line.startsWith("From: "))log.push(line)
          continue
        }
        log.push(line.startsWith("A LOGIN ")?"login":line.split(" ").slice(0,imap?4:1).join(" "))
        if(!imap){
          if(line.startsWith("EHLO ")) reply("250 AUTH PLAIN")
          else if(line.startsWith("AUTH PLAIN ")) reply("235 Authenticated")
          else if(line.startsWith("MAIL FROM:")||line.startsWith("RCPT TO:"))reply("250 OK")
          else if(line==="DATA"){reply("354 Go ahead");data=true}
          else if(line==="QUIT")reply("221 Goodbye")
          else reply("500 unexpected")
          continue
        }
        if(line.startsWith("A LOGIN ")) {
          if(line!=='A LOGIN "jules@example.test" "opaque-secret"') {reply("A NO invalid credentials");continue}
        }else if(line==="A CAPABILITY")reply("* CAPABILITY IMAP4rev1 IDLE UIDPLUS")
        else if(line==="A IDLE"){reply("+ idling");continue}
        else if(line.startsWith("A LIST "))reply('* LIST (\\HasNoChildren) "/" "INBOX"')
        else if(line.startsWith("A EXAMINE ")||line.startsWith("A SELECT ")){
          reply("* 1 EXISTS")
          reply("* OK [UIDVALIDITY 42] stable")
          reply("* OK [UIDNEXT 81] next")
        }else if(line.startsWith("A FETCH "))reply("* 1 FETCH (UID 80 FLAGS ())")
        else if(line.startsWith("A UID FETCH ")){
          const msg="From: Ava Kim <ava@example.org>\r\nTo: jules@example.test\r\nSubject: New typography for the launch\r\nMessage-ID: <eighty@example.org>\r\nDate: "+new Date().toUTCString()+"\r\nContent-Type: text/plain\r\n\r\nHere are the updated sketches."
          reply("* 1 FETCH (UID 80 FLAGS () BODY[] {"+msg.length+"}")
          reply(msg+")")
        }else if(line.startsWith("A STATUS "))reply('* STATUS "INBOX" (UNSEEN 1)')
        else if(!line.startsWith("A UID STORE ")&&!line.startsWith("A ENABLE ")) {reply("A BAD invalid command");continue}
        ok()
      }
    })
  })
  server.listen(0,"127.0.0.1")
  await once(server,"listening")
  t.after(()=>{for(const socket of sockets)socket.destroy();server.close()})
  return "127.0.0.1:"+server.address().port
}

test("mixed accounts · swipe between isolated inboxes, confirm per-account writes and restart",async t=>{
  const work=temp()
  t.after(()=>remove(work))
  const cert=join(work,"test.crt"),key=join(work,"test.key")
  execFileSync("openssl",["req","-newkey","rsa:2048","-nodes","-x509","-days","1","-subj","/CN=localhost","-addext","subjectAltName=IP:127.0.0.1","-keyout",key,"-out",cert],{stdio:"ignore"})
  const creds={key:readFileSync(key),cert:readFileSync(cert)}
  const log=[]
  const incoming=await serve(t,creds,"imap",log)
  const outgoing=await serve(t,creds,"smtp",log)
  const provider=new Mixed()
  const ms=await outlook(t,creds,provider)
  const exe=buildFixture(work,{microsoft:ms})
  const ui=new Desktop({exe,provider,env:{SSL_CERT_FILE:cert}})
  t.after(()=>ui.close())
  const shots=process.env.BM_CAPTURE_DIR
  async function capture(name){
    if(!shots)return
    mkdirSync(shots,{recursive:true})
    await ui.xdo(...ui.point(600,32));await wait(300)
    execFileSync("import",["-display",ui.env.DISPLAY,"-window",ui.wid,join(shots,name+".png")],{env:ui.env})
  }
  async function add(y){
    await ui.click(27,25);await wait(250)
    await ui.click(250,73);await wait(250)
    await capture("choose")
    await ui.click(570,y);await wait(260)
  }
  async function type(s){await ui.xdo("type","--delay","2",s)}
  await ui.launch("--dark")
  await ui.click(570,395);await ui.authorize(address)
  await add(348)
  await capture("microsoft")
  await type("00000000-0000-4000-8000-000000000001")
  await ui.key("Return")
  await ui.authorize("maya@example.test",true).catch(async e=>{await capture("failed-ms");throw e})
  await ui.click(410,25)
  await wait(460)
  await capture("outlook-calendar")
  await ui.click(294,25)
  await add(480)
  await capture("custom")
  await ui.click(481,455)
  await wait(320)
  await capture("advanced")
  await ui.click(514,386);await type(ms+"/calendar/")
  await ui.click(530,458);await type(ms+"/contacts/")
  await ui.click(738,545)
  await wait(310)
  await type("jules@example.test")
  await ui.key("Tab");await type("opaque-secret")
  await ui.key("Tab");await ui.key("Tab");await type(incoming)
  await ui.key("Tab");await type(outgoing)
  await ui.key("Return")
  await wait(1400)
  await ui.until(()=>log.some(v=>v.startsWith("A UID FETCH")),"IMAP literal batch")
  assert(log.includes("AUTH"))
  await ui.until(()=>log.includes("A IDLE"),"custom inbox IDLE")
  await ui.until(()=>provider.calendar && provider.contactsRead,"CalDAV and CardDAV reports")
  await ui.click(27,25);await wait(250)
  await capture("accounts")
  await ui.key("Escape")
  // Three accounts have different owners. Horizontal motion on the sidebar
  // must visit them in roster order without changing a different mailbox.
  async function selected(index){
    await wait(340)
    await ui.until(async()=>await ui.pixel(101+16*index,682)>0xaaaaaa,"active account "+index)
  }
  async function swipe(button,index){
    await ui.click(110,341,button)
    await ui.xdo(...ui.point(600,32))
    await selected(index)
  }
  async function openConfirmation(){
    await ui.click(989,78)
    await wait(390)
  }
  async function approve(){
    await openConfirmation()
    await ui.click(704,430)
  }
  await selected(2)
  await capture("imap-inbox")
  await openConfirmation()
  await capture("mark-read")
  await ui.key("Escape")
  assert.equal(provider.marks.length,0)
  assert(!log.some(l=>l.startsWith("A UID STORE")))
  await approve()
  await ui.until(()=>log.some(l=>l.startsWith("A UID STORE")),"custom account write")
  await wait(430)
  assert.equal(provider.marks.length,0)
  await capture("read-complete")
  await openConfirmation()
  await capture("empty-confirm")
  await ui.key("Escape")
  await swipe(6,1)
  await capture("outlook-inbox")
  await approve()
  await ui.until(()=>provider.marks.length===1,"Outlook write")
  assert.equal(provider.marks[0][0],"maya@example.test")
  assert.equal(provider.marks[0][1].isRead,true)
  await swipe(6,0)
  await ui.until(()=>provider.msPreview && provider.graphYears.size===20 && provider.davYears.size===20,
    "newest-first Graph inbox and all full years of Graph and CalDAV")
  await capture("google-inbox")
  // Keep the Gmail write in flight while switching. A foreground switch
  // must not wait for, cancel or replay that write in the Outlook session.
  let acknowledge
  provider.holdRead=new Promise(resolve=>{acknowledge=resolve})
  t.after(()=>acknowledge())
  await approve()
  await ui.until(()=>provider.marks.length===2,"Google write")
  const [account,body]=provider.marks[1]
  assert.equal(account,address)
  assert.deepEqual(body.removeLabelIds,["UNREAD"])
  assert.deepEqual(body.ids,["a123"])
  await swipe(7,1)
  acknowledge()
  await wait(340)
  await swipe(7,2)
  await ui.key("ctrl+1")
  await selected(0)
  await ui.click(133,682)
  await ui.xdo(...ui.point(600,32))
  await selected(2)
  assert.equal(log.filter(l=>l.startsWith("A UID STORE")).length,1)
  assert.equal(provider.marks.length,2)
  assert.equal(provider.failure,undefined)
  await ui.quit()
  log.length=0
  await ui.launch("--light")
  await ui.until(()=>log.some(v=>v.startsWith("A EXAMINE")),"saved server credentials")
  await ui.key("ctrl+1")
  await wait(400)
  await ui.key("ctrl+3")
  await wait(900)
  await capture("reconnect")
  await ui.key("ctrl+n")
  await wait(320)
  await type("test-recipient@example.test")
  await ui.key("Tab")
  await type("Private test")
  await ui.key("Tab")
  await type("Local submission")
  await ui.key("ctrl+Return")
  await wait(520)
  await capture("sent")
  await ui.until(()=>log.includes("ACCEPTED"),"SMTP DATA accepted on loopback",19000)
  assert(log.includes("From: jules@example.test"))
  assert(log.includes("To: test-recipient@example.test"))
  assert.equal(log.filter(v=>v==="ACCEPTED").length,1)
  await ui.quit()
})

async function outlook(t,credentials,provider) {
  const ms="maya@example.test"
  const id="msg+/abc="
  const message={id,conversationId:"thread-a",parentFolderId:"folder-inbox",isRead:false,
    receivedDateTime:new Date().toISOString(),bodyPreview:"Our April sessions are on the calendar.",
    internetMessageHeaders:[{name:"From",value:"Noah Park <noah@example.test>"},
      {name:"Subject",value:"Revised calendar for April"},{name:"To",value:ms}]}
  const serve=httpsServer(credentials,async (req,res)=>{
    const send=(b,status=200)=>{res.writeHead(status,{"Content-Type":"application/json"});res.end(typeof b==="string"?b:JSON.stringify(b))}
    try {
      const url=new URL(req.url,"https://localhost")
      const path=url.pathname
      let raw=""
      for await(const part of req)raw+=part
      if(path==="/calendar/" || path==="/contacts/"){
        assert.equal(req.method,"REPORT")
        assert.equal(req.headers.authorization,"Basic "+Buffer.from("jules@example.test:opaque-secret").toString("base64"))
        assert.equal(req.headers.depth,"1")
        const day=new Date().toISOString().slice(0,10).replaceAll("-","")
        const calendar=path==="/calendar/"
        assert(raw.includes(calendar?"calendar-query":"addressbook-query"))
        if(calendar){
          provider.calendar=true
          const [,start,end]=raw.match(/<expand start="(.*?)" end="(.*?)"/)
          const stamp=s=>Date.UTC(+s.slice(0,4),+s.slice(4,6)-1,+s.slice(6,8))
          if(stamp(end)-stamp(start)>360*86400000)provider.davYears.add(start)
        }
        else provider.contactsRead=true
        const part=calendar?"calendar-data":"address-data"
        const doc=calendar?"BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:one\nDTSTART:"+day+"T100000Z\nDTEND:"+day+"T110000Z\nSUMMARY:Lunch\nEND:VEVENT\nEND:VCALENDAR":"BEGIN:VCARD\nFN:Anna\nEMAIL:anna@example.org\nEND:VCARD"
        return send('<multistatus xmlns="DAV:"><response><href>'+path+'one</href><propstat><prop><getetag>"one"</getetag><'+part+'>'+doc+'</'+part+'></prop></propstat></response></multistatus>',207)
      }
      if(path.endsWith("/oauth2/v2.0/token")){
        assert(!req.headers.authorization)
        const form=Object.fromEntries(new URLSearchParams(raw))
        assert.equal(form.client_id,"00000000-0000-4000-8000-000000000001")
        assert(!form.client_secret)
        const [status,data]=provider.reply({kind:1,body:raw,path:"/token"})
        return send(data,status)
      }
      const account=provider.accounts.get(req.headers.authorization?.replace("Bearer ",""))
      assert.equal(account,ms)
      assert.match(req.headers.prefer,/ImmutableId/)
      if(path==="/v1.0/me")return send({id:"account-2",mail:ms,displayName:"Maya Chen"})
      if(path==="/v1.0/$batch"){
        const {requests}=JSON.parse(raw)
        assert(requests.length>0&&requests.length<=20)
        const responses=requests.map(op=>{
          assert.match(op.headers.Prefer,/ImmutableId/)
          if(op.url.startsWith("/me/mailFolders/"))return {id:op.id,status:200,body:{id:"folder-"+op.url.split("/")[3].split("?")[0]}}
          assert(op.url.startsWith("/me/messages/"+encodeURIComponent(id)))
          if(op.method==="PATCH"){
            assert.equal(op.body.isRead,true)
            message.isRead=true
            provider.marks.push([ms,op.body])
          }
          return {id:op.id,status:200,body:message}
        })
        return send({responses:responses.reverse()})
      }
      if(path.endsWith("/mailFolders"))return send({value:[]})
      if(path.endsWith("/inbox"))return send({unreadItemCount:message.isRead?0:1})
      if(path.endsWith("/contacts"))return send({value:[{displayName:"Noah Park",emailAddresses:[{address:"noah@example.test"}]}]})
      if(path.endsWith("/calendars"))return send({value:[{id:"test-calendar",name:"Studio",isDefaultCalendar:true,canEdit:true}]})
      if(path.endsWith("/calendarView")){
        assert(url.searchParams.has("startDateTime")&&url.searchParams.has("endDateTime"))
        provider.msEvents=true
        const start=url.searchParams.get("startDateTime")
        if(Date.parse(url.searchParams.get("endDateTime"))-Date.parse(start)>360*86400000)
          provider.graphYears.add(start)
        const day=new Date().toISOString().slice(0,10)
        const value=[["Design review","10","11"],["Project kickoff","13","14"]].map(([subject,start,end],i)=>({
          subject,id:"event-"+i,isOrganizer:true,webLink:"https://outlook.office.com/calendar",
          start:{dateTime:day+"T"+start+":00:00",timeZone:"UTC"},
          end:{dateTime:day+"T"+end+":00:00",timeZone:"UTC"},
          organizer:{emailAddress:{address:ms}},location:{displayName:"Studio"},isReminderOn:true,reminderMinutesBeforeStart:10
        }))
        return send({value})
      }
      if(path.endsWith("/delta"))return send({"@odata.deltaLink":"https://graph.microsoft.com/v1.0/me/mailFolders/inbox/messages/delta?$deltatoken=next",value:[]})
      if(path.endsWith("/inbox/messages") && url.searchParams.get("$top")==="10"){
        assert.equal(url.searchParams.get("$orderby"),"receivedDateTime desc")
        provider.msPreview=true
      }
      if(path.endsWith("/messages"))return send({value:path.includes("/drafts/")?[]:[{id}]})
      if(path.endsWith("/$value"))return send("From: Noah Park <noah@example.test>\r\nSubject: Revised calendar for April\r\nTo: "+ms+"\r\n\r\nOur April sessions are on the calendar.")
      throw new Error("Unexpected Graph method or path "+req.method+" "+path)
    }catch(error){provider.failure=error;send({},400)}
  })
  serve.listen(0,"127.0.0.1")
  await once(serve,"listening")
  t.after(()=>{serve.closeAllConnections();serve.close()})
  return "https://127.0.0.1:"+serve.address().port
}
