// Use the production redirect and streaming code against an isolated TLS
// server. Only this disposable translation unit knows about the test CA.
import assert from "node:assert/strict"
import { execFile, execFileSync } from "node:child_process"
import { once } from "node:events"
import { readFileSync, writeFileSync, copyFileSync } from "node:fs"
import { createServer } from "node:https"
import { join } from "node:path"
import { test } from "node:test"
import { promisify } from "node:util"
import { root, temp, remove } from "./desktop.mjs"

test("release transport streams the ZIP, bounds redirects and sends no credentials", async t => {
  const work=temp()
  t.after(() => remove(work))
  const key=join(work,"server.key"), cert=join(work,"server.pem")
  execFileSync("openssl",["req","-newkey","rsa:2048","-nodes","-x509","-days","1","-subj","/CN=localhost",
    "-addext","subjectAltName=DNS:localhost","-keyout",key,"-out",cert],{stdio:"pipe"})
  const requests=[]
  const prefix="/repo/releases/"
  const server=createServer({key:readFileSync(key),cert:readFileSync(cert)},(req,res) => {
    requests.push({url:req.url,headers:req.headers})
    const path=req.url.slice(prefix.length)
    const redirect={start:prefix+"asset",loop:prefix+"loop",outside:"/untrusted/asset"}[path]
    if (redirect) {
      res.writeHead(302,{Location:redirect,"Set-Cookie":"fixture=discard"})
      res.end("html")
    } else if (path==="asset") res.end(Buffer.from(Array.from({length:257*256},(_,i)=>i&255)))
    else res.writeHead(404).end("missing")
  })
  server.listen(0,"127.0.0.1")
  await once(server,"listening")
  t.after(() => server.close())
  const url="https://localhost:"+server.address().port+prefix
  const head=readFileSync(join(root,"native/release.h"),"utf8")
  writeFileSync(join(work,"release.h"),head.replace("https://updates.boltmail.invalid/releases/",url))
  const body=readFileSync(join(root,"native/release_http.h"),"utf8")
  writeFileSync(join(work,"release_http.h"),body.replace("SET_RELEASE(CURLOPT_NOSIGNAL,1L);",
    'SET_RELEASE(CURLOPT_NOSIGNAL,1L); SET_RELEASE(CURLOPT_CAINFO, "' + cert + '");'))
  copyFileSync(join(root,"native/https.c"),join(work,"https.c"))
  writeFileSync(join(work,"check.c"),[
    '#include "https.c"', '#include <assert.h>',
    'static bool receive(void *context, Bytes bytes, size_t count) {',
    '    size_t *at = context;',
    '    for (size_t i=0; i<count; ++i) if (bytes[i]!=(uint8_t)(*at+i)) return false;',
    '    *at+=count; return true;',
    '}',
    'int main(void) {',
    '    atomic_bool stop = false; size_t n = 0;',
    '    assert(bm_release_get(BM_RELEASE_ROOT "start",&stop,receive,&n)==200 && n==257*256);',
    '    n = 0;',
    '    assert(bm_release_get(BM_RELEASE_ROOT "missing",&stop,receive,&n)==404 && !n);',
    '    assert(bm_release_get(BM_RELEASE_ROOT "outside",&stop,receive,&n)==-1 && !n);',
    '    assert(bm_release_get(BM_RELEASE_ROOT "loop",&stop,receive,&n)==-1 && !n);',
    '    atomic_store(&stop,true);',
    '    assert(bm_release_get(BM_RELEASE_ROOT "start",&stop,receive,&n)==-1 && !n);',
    '}',
  ].join("\n"))
  execFileSync("clang",["-O1","-ffunction-sections","-fdata-sections","-Wl,--gc-sections","-std=c23","-D_GNU_SOURCE",
    "-I",join(root,"native"),"check.c","-pthread","-ldl","-o","check"],{cwd:work})
  await promisify(execFile)(join(work,"check"),[],{cwd:work,env:{...process.env,NO_PROXY:"*",no_proxy:"*"},timeout:15000})
  assert.deepEqual(requests.map(r=>r.url),["start","asset","missing","outside",...Array(5).fill("loop")].map(s=>prefix+s))
  for (const {headers} of requests) {
    assert.equal(headers["user-agent"],"Boltmail Updater")
    for (const name of ["authorization","cookie","referer"]) assert(!headers[name])
  }
})
