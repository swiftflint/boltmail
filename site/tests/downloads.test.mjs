import assert from "node:assert/strict"
import { test } from "node:test"
import { platform, supported, builds, downloadURL } from "../assets/platform.mjs"
import { targets } from "../../tools/release.mjs"

const releases = "https://github.com/example/boltmail/releases"
const source = "example/boltmail"
const mac = "macos-arm64", linux = "linux-x86_64", win = "windows-x86_64"

test("prefer desktop hints and handle frozen platform strings", () => {
  for (const [platformName, userAgent, result] of [
    ["MacIntel", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)", mac],
    ["", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)", mac],
    ["Win32", "Mozilla/5.0 (Windows NT 10.0; Win64; x64)", win],
    ["Win32", "Mozilla/5.0 (Windows NT 10.0; WOW64)", win],
    ["Linux x86_64", "Mozilla/5.0 (X11; Linux x86_64)", linux],
    ["", "Mozilla/5.0 (X11; Ubuntu; Linux x86_64)", linux],
  ]) assert.equal(platform({ platform:platformName, userAgent }), result)
  assert.equal(platform({ userAgentData:{ platform:"macOS" } }), mac)
  assert.equal(platform({ userAgentData:{ platform:"Windows" } }), win)
  assert.equal(platform({ userAgentData:{ platform:"Linux" } }), linux)
  assert.equal(supported(mac,{architecture:"x86",bitness:"64"}), false)
  assert.equal(supported(mac,{architecture:"arm",bitness:"64"}), true)
  assert.equal(supported(win,{architecture:"x86",bitness:"32",wow64:true}), true)
  assert.equal(supported(win,{architecture:"x86",bitness:"32"}), false)
  assert.equal(supported(linux,{architecture:"arm"}), false)
})

test("use the generic link on phones, tablets, unsupported CPUs and unknown desktops", () => {
  for (const device of [
    {}, { platform:"iPhone" }, { platform:"iPad" },
    { platform:"MacIntel", maxTouchPoints:5, userAgent:"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15)" },
    { platform:"Linux armv8l" }, { platform:"Linux aarch64" }, { platform:"Linux i686" },
    { platform:"Linux x86_64",userAgent:"Mozilla/5.0 (X11; CrOS x86_64)" },
    { platform:"Linux x86_64",userAgent:"Linux; Android 15" },
    { userAgentData:{ platform:"Linux",mobile:true } },
    { userAgentData:{ platform:"Chrome OS" } },
    { userAgent:"Mozilla/5.0 (Windows Phone 10.0; Android 6.0)" },
  ]) assert.equal(platform(device),"")
})

test("every supported package maps to its exact latest asset without following response-supplied URLs", async () => {
  assert.deepEqual(Object.keys(builds).sort(),Object.keys(targets).sort())
  for (const target of Object.keys(targets)) {
    const name="Boltmail-"+target+(target===mac?".dmg":".zip")
    const url=await downloadURL(target,async (api,opts)=>{
      assert.equal(api,"https://api.github.com/repos/example/boltmail/releases/latest")
      assert.equal(opts.credentials,"omit")
      return Response.json({assets:[{name,state:"uploaded",browser_download_url:"https://other.invalid"}]})
    },source)
    assert.equal(url,releases+"/latest/download/"+name)
  }
})

test("Mac installs use the DMG even when GitHub lists the updater ZIP first", async () => {
  const zip = {name:"Boltmail-macos-arm64.zip",state:"uploaded"}
  const dmg = {name:"Boltmail-macos-arm64.dmg",state:"uploaded"}
  const resolve = assets => downloadURL(mac, async () => Response.json({assets}), source)
  assert.equal(await resolve([zip,dmg]),releases+"/latest/download/"+dmg.name)
  assert.equal(await resolve([zip]),releases)
  assert.equal(await resolve([zip,{...dmg,state:"new"}]),releases)
})

test("no release, unpublished files, missing targets and API failures have a working fallback", async () => {
  const assets=[{name:"Boltmail-"+mac+".dmg",state:"uploaded"}]
  for(const request of [
    async()=>new Response(null,{status:404}), async()=>new Response(null,{status:403}),
    async()=>{throw new Error("offline")}, async()=>new Response("invalid"),
    async()=>Response.json({draft:true,assets}), async()=>Response.json({prerelease:true,assets}),
    async()=>Response.json({assets:[]}), async()=>Response.json({assets:[{...assets[0],state:"new"}]}),
  ]) assert.equal(await downloadURL(mac,request,source),releases)
  assert.equal(await downloadURL(win,async()=>Response.json({assets}),source),releases)
})
