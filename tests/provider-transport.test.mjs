// Real Blood provider entry point on the native network worker. Only the
// disposable copy maps Fastmail and STARTTLS endpoints to loopback ports.
import assert from "node:assert/strict"
import { execFile, execFileSync } from "node:child_process"
import { once } from "node:events"
import { readFileSync, writeFileSync } from "node:fs"
import { createServer } from "node:net"
import { join } from "node:path"
import { test } from "node:test"
import { createSecureContext, TLSSocket } from "node:tls"
import { promisify } from "node:util"
import { temp, remove, stageFixture } from "./desktop.mjs"

const run = promisify(execFile)
const entry = [
  "pub fn main() -> u8 {",
  "    provide { std.sys.Host, Platform, WireIO, Network } {",
  '        if false { let _ = provider_worker(0, "", "", "", "", "") }',
  "        let args = std.os.args()",
  '        if args.len() != 1 { return 1 }',
  '        if Network.submit(12,"POST","mailbox:connect","",args[0],"") != 1 { return 2 }',
  '        let deadline = Platform.millis()+8000',
  '        while Platform.millis() < deadline {',
  '            if collect_reply() is .Some(reply) {',
  '                if Platform.write_line(std.text.show(reply.status)) != 1 { return 3 }',
  '                return 0',
  '            }',
  '        }',
  '        return 4',
  '    }',
  '}'
].join("\n")

test("Fastmail XOAUTH2 and mandatory STARTTLS use verified transport before credentials",async t=>{
  const work=temp()
  t.after(()=>remove(work))
  const key=join(work,"server.key"),cert=join(work,"server.pem")
  execFileSync("openssl",["req","-newkey","rsa:2048","-nodes","-x509","-days","1","-subj","/CN=localhost",
    "-addext","subjectAltName=IP:127.0.0.1","-keyout",key,"-out",cert],{stdio:"pipe"})
  const secureContext=createSecureContext({key:readFileSync(key),cert:readFileSync(cert)})
  let mode="ok"
  const log=[], sockets=new Set()
  async function listen(smtp,upgrade) {
    const server=createServer(socket=>{
      sockets.add(socket)
      socket.on("close",()=>sockets.delete(socket))
      socket.on("error",()=>{})
      const greet=smtp?"220 Welcome":"* OK Welcome"
      function secure(){
        const stream=new TLSSocket(socket,{isServer:true,secureContext})
        stream.on("error",()=>{})
        if(!upgrade)stream.write(greet+"\r\n")
        lines(stream,true)
      }
      function lines(stream,tls){
        let data=""
        function receive(chunk){
          data+=chunk.toString()
          for(;;){
            const at=data.indexOf("\r\n")
            if(at<0)break
            const line=data.slice(0,at)
            data=data.slice(at+2)
            log.push([tls,line])
            const reply=v=>stream.write(v+"\r\n")
            if(!tls){
              if(line.startsWith("EHLO ")) { reply("250 STARTTLS");continue }
              if(mode==="refuse"){reply(smtp?"454 unavailable":"T NO unavailable");continue}
              stream.off("data",receive)
              reply(smtp?"220 Upgrade":"T OK Upgrade")
              secure()
              return
            }
            if(line==="A AUTHENTICATE XOAUTH2")reply(mode==="early"?"A OK unexpected":"+ ")
            else if(line.startsWith("A LOGIN "))reply("A OK authenticated")
            else if(line.startsWith("EHLO "))reply("250 AUTH PLAIN XOAUTH2")
            else if(line.startsWith("AUTH XOAUTH2 "))reply(mode==="reject"?"334 challenge":"235 signed in")
            else if(line.startsWith("AUTH PLAIN "))reply("235 signed in")
            else if(line)reply(mode==="denied"?"A NO denied":"A OK authenticated")
          }
        }
        stream.on("data",receive)
      }
      if(upgrade){socket.write(greet+"\r\n");lines(socket,false)}
      else secure()
    })
    server.listen(0,"127.0.0.1")
    await once(server,"listening")
    t.after(()=>{for(const socket of sockets)socket.destroy();server.close()})
    return server.address().port
  }
  const imap=await listen(false,false),smtp=await listen(true,false)
  const startImap=await listen(false,true),startSmtp=await listen(true,true)
  const pkg=stageFixture(work)
  function patch(file,from,to){
    const path=join(pkg,file)
    const source=readFileSync(path,"utf8")
    const updated=source.replace(from,to)
    assert.notEqual(updated,source)
    writeFileSync(path,updated)
  }
  patch("src/mail/provider_setup.blood","imap.fastmail.com:993","127.0.0.1:"+imap)
  patch("src/mail/provider_setup.blood","smtp.fastmail.com:465","127.0.0.1:"+smtp)
  patch("native/socket.c","    char service[8];",
    '    if (strcmp(p->host,"127.0.0.1")) abort();\n    if(port==143) port='+startImap+';\n    if(port==587) port='+startSmtp+';\n    char service[8];')
  patch("src/main.blood",/^pub fn main\(\)[\s\S]*$/m,()=>entry)
  execFileSync("blood",["pkg","fetch"],{cwd:pkg})
  const windows=process.platform==="win32"
  const exe=join(work,windows?"provider.exe":"provider")
  execFileSync("blood",["build","--dev","-o",exe],{cwd:pkg})
  const id="owner@example.test"
  const client={id,provider:"fastmail",incoming:"localhost:143",outgoing:"localhost:587",smtp_secret:"should-never-be-sent"}
  async function check(which,expected,account=client,trust=true){
    log.length=0
    mode=which
    const auth=JSON.stringify({client:account,access:"token",address:id})
    const env={...process.env,SSL_CERT_FILE:trust?cert:join(work,"missing"),SSL_CERT_DIR:work}
    const {stdout}=await run(exe,[auth],{env,timeout:12000})
    assert.equal(stdout.trim(),String(expected),JSON.stringify(log))
  }
  await check("untrusted",-7,client,false)
  assert.deepEqual(log,[])
  const password={id,provider:"imap",incoming:"127.0.0.1:143",outgoing:"127.0.0.1:587"}
  await check("refuse",-7,password)
  assert.deepEqual(log,[[false,"T STARTTLS"]])
  // Windows trusts only its own certificate store, which a test must not change.
  if(windows){
    await check("upgrade",-7,password)
    assert(!log.some(([,s])=>s.includes("LOGIN") || s.includes("PLAIN")))
    return
  }
  const payload=Buffer.from("user="+id+"\x01auth=Bearer token\x01\x01").toString("base64")
  await check("ok",200)
  assert.deepEqual(log.map(r=>r[1]),["A AUTHENTICATE XOAUTH2",payload,"EHLO [127.0.0.1]","AUTH XOAUTH2 "+payload])
  await check("early",400)
  assert.deepEqual(log.map(r=>r[1]),["A AUTHENTICATE XOAUTH2"])
  await check("denied",401)
  assert.equal(log.length,2)
  await check("reject",401)
  assert(!log.some(([,s])=>s.includes("PLAIN") || s.includes("LOGIN")))
  await check("upgrade",200,password)
  assert.deepEqual(log.filter(([tls])=>!tls).map(row=>row[1]),["T STARTTLS","EHLO [127.0.0.1]","STARTTLS"])
  assert(log.some(([tls,line])=>tls && line.startsWith("A LOGIN ")))
  assert(log.some(([tls,line])=>tls && line.startsWith("AUTH PLAIN ")))
})
