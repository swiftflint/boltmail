import assert from "node:assert/strict"
import { execFileSync } from "node:child_process"
import { createHash, generateKeyPairSync, sign, verify } from "node:crypto"
import { readFileSync, writeFileSync, mkdirSync, copyFileSync, existsSync, readdirSync, symlinkSync, unlinkSync } from "node:fs"
import { join, dirname } from "node:path"
import { test } from "node:test"
import { setTimeout as wait } from "node:timers/promises"
import { root, temp, remove } from "./desktop.mjs"
import { checkTag, markLatest, projectVersion, packageApp, signRelease, signedPacket, targets, descriptor, zip, verifyArchive } from "../tools/release.mjs"

const keys = generateKeyPairSync("rsa", { modulusLength:3072 })
const version = projectVersion()

test("release tags match all three declared versions and cannot demote a newer release", t => {
  for (const tag of [version, "v"+version]) checkTag(tag,version)
  for (const tag of ["main","v","V"+version,"v1","v00.2.1",version+"-rc1",version+" ", version+"\n", "../bin"])
    assert.throws(() => checkTag(tag, version))
  assert.equal(markLatest("1.11.0",["v1.9.4","2.1.0-beta.0"]),true)
  assert.equal(markLatest("1.11.0",["v1.12.0"]),false)
  assert.throws(() => markLatest("1.11.0",["v1.11.0"]))
  const base = temp()
  t.after(() => remove(base))
  const names = ["package.blood","src/updates.blood","packaging/Info.plist"]
  for (const name of names) {
    mkdirSync(dirname(join(base,name)), { recursive:true })
    copyFileSync(join(root,name),join(base,name))
  }
  for (const name of names) {
    const file = join(base,name)
    const source = readFileSync(file,"utf8")
    writeFileSync(file,source.replace(version,"987.6.54"))
    assert.throws(() => projectVersion(base))
    writeFileSync(file,source)
  }
})

test("all three release packages and descriptors are reproducible and verifiable", t => {
  const base = temp()
  t.after(() => remove(base))
  const out = join(base,"packages")
  for (const [target,spec] of Object.entries(targets)) {
    for (const name of spec.required) {
      const file = join(base,"dist",spec.root,name)
      mkdirSync(dirname(file),{recursive:true})
      if (name.endsWith("Info.plist")) copyFileSync(join(root,"packaging/Info.plist"),file)
      else writeFileSync(file,"test content")
    }
    if (target==="macos-arm64") {
      // The unnotarized input is safe to transfer between jobs but must
      // never acquire a signed updater manifest.
      packageApp(target,out,version,base)
      const path=join(out,"Boltmail-macos-arm64.zip")
      const input=readFileSync(path)
      const inspect=tag=>execFileSync(process.execPath,[join(root,"tools/release.mjs"),"verify",
        "--target",target,"--tag",tag,"--out",out],{stdio:"pipe"})
      inspect("v"+version)
      assert.throws(()=>inspect("v"+version+"-rc"))
      writeFileSync(path,input.subarray(0,input.length-1))
      assert.throws(()=>inspect(version))
      assert.throws(()=>signedPacket(target,input,"v"+version,keys.privateKey,keys.publicKey),/ticket/)
      writeFileSync(join(base,"dist",spec.root,"Contents/CodeResources"),"test ticket")
    }
    packageApp(target,out,version,base)
    const file = join(out,"Boltmail-"+target+".zip")
    const first = readFileSync(file)
    packageApp(target,out,version,base)
    assert.deepEqual(readFileSync(file),first)
    execFileSync("unzip",["-t",file])
    const corrupt = Buffer.from(first)
    corrupt[51] ^= 1
    assert.throws(() => verifyArchive(target,corrupt,version))
    assert.throws(() => verifyArchive(target,Buffer.concat([first,Buffer.from("x")]),version))
  }
  const tag = "v"+version
  const image = join(out,"Boltmail-macos-arm64.dmg")
  assert.throws(() => signRelease(out,tag,keys.privateKey,keys.publicKey),/ENOENT/)
  writeFileSync(image,"")
  assert.throws(() => signRelease(out,tag,keys.privateKey,keys.publicKey),/Invalid archive/)
  writeFileSync(image,"signed installer fixture")
  const wrong = generateKeyPairSync("rsa",{modulusLength:2048})
  assert.throws(() => signRelease(out,tag,keys.privateKey,wrong.publicKey))
  assert.equal(readdirSync(out).length,4)
  signRelease(out,tag,keys.privateKey,keys.publicKey)
  assert.equal(readdirSync(out).length,8)
  const sums = readFileSync(join(out,"SHA256SUMS.txt"),"utf8").trim().split("\n")
  assert.equal(sums.length,7)
  assert.ok(sums.some(line => line.endsWith("  Boltmail-macos-arm64.dmg")))
  for (const entry of sums) {
    const [sha,name] = entry.split("  ")
    const data = readFileSync(join(out,name))
    assert.equal(createHash("sha256").update(data).digest("hex"),sha)
    if (name.endsWith(".update")) {
      assert.equal(data.length,512)
      assert(verify("sha256",data.subarray(0,128),keys.publicKey,data.subarray(128)))
    }
  }
  writeFileSync(join(base,"dist/Boltmail.app/secret.json"),"fake test data")
  assert.throws(() => packageApp("macos-arm64",out,version,base))
  writeFileSync(join(base,"dist/Boltmail.exe"), Buffer.alloc(10_000_001))
  assert.throws(() => packageApp("windows-x86_64",out,version,base))
})

test("source staging rejects links, private material, repeated staging and oversized bundles", t => {
  const base = temp()
  t.after(() => remove(base))
  const tool = join(base,"build-helper")
  execFileSync("clang++",["-std=c++17",join(root,"tools/build-support.cpp"),"-o",tool])
  for (const dir of ["native","assets","src"]) mkdirSync(join(base,dir))
  for (const name of ["package.blood","package.lock","assets/demo.pem","assets/AuthKey_example.p8","src/.env.local",
    "assets/client_secret_test.json","native/credentials.json","assets/demo.PFX","src/token-1.json","src/ok.blood"])
    writeFileSync(join(base,name),name)
  const invoke = (...args) => execFileSync(tool,args,{cwd:base,stdio:"pipe"})
  invoke("--stage","source")
  assert.deepEqual(readdirSync(join(base,"source/src")),["ok.blood"])
  assert.deepEqual(readdirSync(join(base,"source/assets")),[])
  assert.deepEqual(readdirSync(join(base,"source/native")),[])
  assert.throws(() => invoke("--stage","source"))
  symlinkSync("ok.blood",join(base,"src/link"))
  assert.throws(() => invoke("--stage","other"))
  writeFileSync(join(base,"source/padding"),Buffer.alloc(10_000_000))
  invoke("--check-size","source/padding")
  assert.throws(() => invoke("--check-size","source"))
})

function compile(base,windows) {
  const src = ["tests/update_driver.c","native/system.c"].map(name => join(root,name))
  mkdirSync(join(base,"native"))
  mkdirSync(join(base,"assets"))
  for (const name of readdirSync(join(root,"native")).filter(n => n.startsWith("release") || ["bridge.h","network.h","update.c"].includes(n)))
    copyFileSync(join(root,"native",name),join(base,"native",name))
  writeFileSync(join(base,"assets/release-public.der"),keys.publicKey.export({format:"der",type:"pkcs1"}))
  for (const name of ["original","upgrade"]) {
    const cc = ["-std=c23","-Inative","-D_GNU_SOURCE","-O1","-ffunction-sections","-fdata-sections"]
    if (name === "upgrade") cc.push("-DUPGRADED")
    if (windows) {
      execFileSync("clang",[...cc,"--target=x86_64-w64-windows-gnu","-DUNICODE","-D_UNICODE","-c",...src],{cwd:base})
      execFileSync("x86_64-w64-mingw32-gcc",["update_driver.o","system.o","-Wl,--gc-sections","-lbcrypt",
        "-lcrypt32","-ladvapi32","-lws2_32","-o",name+".exe"],{cwd:base})
    } else {
      if (process.env.BM_SANITIZE) cc.push("-fsanitize=address,undefined","-fno-omit-frame-pointer")
      execFileSync("clang",[...cc,...src,"-Wl,--gc-sections","-lmbedcrypto","-lsodium","-pthread","-o",name],{cwd:base})
    }
  }
}

function filesFor(target,image) {
  const spec = targets[target]
  return new Map(spec.required.map((p,i) => [p ? spec.root+"/"+p : spec.root, i ? Buffer.from("fixture\n") : image]))
}

for (const windows of process.env.BOLTMAIL_TEST_WINE ? [false,true] : [false]) {
  const target = windows ? "windows-x86_64" : "linux-x86_64"
  test("native updater · " + target, async t => {
    const base=temp()
    t.after(() => remove(base))
    compile(base,windows)
    const original = join(base,windows ? "original.exe" : "original")
    const upgrade = readFileSync(join(base,windows ? "upgrade.exe" : "upgrade"))
    const image = zip(filesFor(target,upgrade))
    const tag = "v0.1.1"
    const packet = signedPacket(target,image,tag,keys.privateKey,keys.publicKey)
    const scenario = (name, check) => t.test(name, async () => {
      const dir = temp()
      try {
        const home = join(dir,"Local data")
        const app = join(dir,windows ? "Boltmail.exe" : "Boltmail/boltmail")
        const archive = join(dir,"Boltmail-"+target+".zip")
        const channel = join(dir,"Boltmail-"+target+".update")
        const marker = join(home,"release.install"), pending = join(home,"release.pending")
        const launch = join(dir,"launched")
        mkdirSync(home,{mode:0o700})
        mkdirSync(dirname(app),{recursive:true})
        copyFileSync(original,app)
        writeFileSync(archive,image)
        writeFileSync(channel,packet)
        const osPath = path => windows ? "Z:"+path.replaceAll("/","\\") : path
        const run = (steps, env={}) => execFileSync(windows ? process.env.BOLTMAIL_TEST_WINE : app,
          [...(windows ? [app] : []),...steps.split(" ")], {cwd:dir,timeout:60000,env:{
            ...process.env,BOLTMAIL_HOME:osPath(home),BOLTMAIL_TEST_RELEASE:osPath(dir),...env }})
        const started = async version => {
          for (let i=0;i<200 && (!existsSync(launch) || !readFileSync(launch).length);++i) await wait(12)
          assert.equal(readFileSync(launch,"utf8"),version)
          assert(!existsSync(marker) && !existsSync(pending))
          assert.deepEqual(readFileSync(app),version==="0.1.1" ? upgrade : readFileSync(original))
        }
        await check({home,app,dir,archive,channel,marker,pending,run,started})
      } finally { remove(dir) }
    })
    await scenario("Restart and preserve the profile", async ({run,home,dir,started}) => {
      const account = join(home,"account.bm")
      writeFileSync(account,"kept")
      run("2=-1 3=-1 5=-1 1=2 2=4 3=6 5=6")
      await started("0.1.1")
      assert.equal(readFileSync(account,"utf8"),"kept")
      assert(!readdirSync(dir).some(f=>f.startsWith(".boltmail-update-")))
      const requests = readFileSync(join(dir,"requests"),"utf8")
      assert(requests.includes("latest/download/") && requests.includes("download/v0.1.1/"))
    })
    await scenario("Restart later offline", async ({run,started,marker,pending}) => {
      run("1=2 2=4 4=4")
      assert.deepEqual(readFileSync(marker),packet)
      assert.deepEqual(readFileSync(pending),Buffer.concat([packet,image]))
      run("0=0",{BOLTMAIL_TEST_OFFLINE:"1"})
      await started("0.1.1")
    })
    await scenario("Abort, reuse the verified bytes, avoid duplicate requests", ({run,marker,pending,dir}) => {
      run("1=2 2=-3 3=6 6=4",{BOLTMAIL_TEST_DELAY:"2"})
      run("1=4 3=6",{BOLTMAIL_TEST_OFFLINE:"1"})
      assert(!existsSync(marker) && existsSync(pending))
      assert.equal(readFileSync(join(dir,"requests"),"utf8").trim().split("\n").length,2)
    })
    await scenario("Incomplete and altered downloads", ({run,channel,archive,pending}) => {
      const bad = Buffer.from(packet)
      bad[4] ^= 1
      writeFileSync(channel,bad)
      run("1=10 2=-1")
      writeFileSync(channel,packet)
      writeFileSync(archive,image.subarray(0,-29))
      run("1=2 2=10 3=-1")
      const changed = Buffer.from(image)
      changed[140] ^= 1
      writeFileSync(archive,changed)
      run("1=2 2=10")
      assert(!existsSync(pending))
    })
    await scenario("Reverify after restart", ({run,pending,marker}) => {
      run("1=2 2=4 4=4")
      const data = readFileSync(pending)
      data[data.length-1] ^= 1
      writeFileSync(pending,data)
      run("0=10 1=2")
      assert(!existsSync(marker) && !existsSync(pending))
    })
    await scenario("Wrong target, rollback, private and offline states", ({run,channel}) => {
      for (const v of ["v0.0.9","0.1.0"]) {
        writeFileSync(channel,signedPacket(target,image,v,keys.privateKey,keys.publicKey))
        run("1=7 2=-1")
      }
      const wrong = windows ? "linux-x86_64" : "windows-x86_64"
      writeFileSync(channel,signedPacket(wrong,zip(filesFor(wrong,upgrade)),tag,keys.privateKey,keys.publicKey))
      run("1=10")
      unlinkSync(channel)
      run("1=8")
      run("1=9",{BOLTMAIL_TEST_OFFLINE:"1"})
    })
    await scenario("Even a signed ZIP cannot install a link or unknown member", ({run,archive,channel,pending}) => {
      const entry = filesFor(target,upgrade).keys().next().value
      const linked = Buffer.from(image)
      linked.writeUInt16LE(0o120777,linked.readUInt32LE(linked.length-6)+40)
      for (const bytes of [zip(new Map([["../unrelated",upgrade]])), linked,
        zip(new Map([[entry,Buffer.from("invalid image")]]))]) {
        const payload = descriptor(target,bytes,tag)
        writeFileSync(channel,Buffer.concat([payload,sign("sha256",payload,keys.privateKey)]))
        writeFileSync(archive,bytes)
        // The Windows package has exactly one expected member.
        const badBinary = windows && bytes.length < image.length && bytes.includes("invalid image")
        run(badBinary ? "1=2 2=4 3=10" : "1=2 2=10 3=-1")
        assert(!existsSync(pending))
      }
    })
    await scenario("Interrupted downloads remain unusable", ({run,pending}) => {
      run("1=2 2=-2",{BOLTMAIL_TEST_DELAY:"10"})
      assert(!existsSync(pending))
      run("1=2")
      assert(!existsSync(pending+".part"))
    })
    if (!windows) {
      await scenario("Refuse to replace an installation with unrelated files", ({run,app,home}) => {
        const other = join(dirname(app),"my files")
        writeFileSync(other,"keep")
        run("1=2 2=4 3=12")
        assert.equal(readFileSync(other,"utf8"),"keep")
        unlinkSync(other)
        symlinkSync(home,other)
        run("1=4 3=12")
        assert(existsSync(other))
      })
      await scenario("Rollback when the replacement fails to launch", async ({run,started,archive,channel}) => {
        const data = zip(filesFor(target,upgrade.subarray(0,20)))
        writeFileSync(archive,data)
        writeFileSync(channel,signedPacket(target,data,tag,keys.privateKey,keys.publicKey))
        run("1=2 2=4 3=6 5=6")
        await started("0.1.0")
      })
    }
  })
}
