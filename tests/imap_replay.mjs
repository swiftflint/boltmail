// Called only by tools/measure-import.sh --wire in a disposable package.
// Node and the test CA are never part of a Boltmail build.
import assert from "node:assert/strict"
import { execFileSync, spawn } from "node:child_process"
import { once } from "node:events"
import { mkdirSync, readFileSync, realpathSync, writeFileSync } from "node:fs"
import { basename, join } from "node:path"
import { createServer } from "node:tls"
import { setTimeout as wait } from "node:timers/promises"

const work = realpathSync(process.argv[2])
assert.match(basename(work), /^boltmail-import\.[a-zA-Z0-9]+$/)
assert.notEqual(work, realpathSync("."))
const bytesPerSecond = 1250000
const latency = 250
const auth = Buffer.from("user=reader@example.test\x01auth=Bearer replay\x01\x01").toString("base64")
const folders = new Map([["All Mail", [0, 99000]], ["Spam", [99000, 600]], ["Trash", [99600, 400]]])

function record(folder, seq) {
  const [offset, count] = folders.get(folder)
  const n = offset + count - seq
  const id = 1800000000000000000n + BigInt(n)
  const flags = folder === "All Mail" ? "\\Inbox" : "\\" + folder
  const date = new Date((50000000 - n) * 60000).toUTCString()
  const stamp = date.slice(5, 16).replaceAll(" ", "-") + date.slice(16, 25)
  const raw = "From: Sam <sam@example.test>\r\nTo: Reader <reader@example.test>\r\n" +
    "Subject: Message " + n + "\r\nMessage-ID: <" + id + "@example.test>\r\n" +
    "Authentication-Results: mx.google.com; dkim=pass header.i=@example.test; dmarc=pass\r\n" +
    "DKIM-Signature: v=1; a=rsa-sha256; c=relaxed/relaxed; d=example.test; s=fixture;\r\n" +
    "\th=from:to:subject:date:message-id; b=" + "a".repeat(344) + "\r\n" +
    "Content-Type: multipart/alternative; boundary=example\r\n\r\n"
  return "* " + seq + " FETCH (X-GM-THRID " + id + " X-GM-MSGID " + id + " X-GM-LABELS (" + flags +
    ') FLAGS (\\Seen) INTERNALDATE "' + stamp + ' +0000" BODY[HEADER.FIELDS (FROM TO SUBJECT MESSAGE-ID ' +
    "AUTHENTICATION-RESULTS DKIM-SIGNATURE CONTENT-TYPE)] {" + Buffer.byteLength(raw) + "}\r\n" + raw + ")\r\n"
}

const exec = (command, args) => execFileSync(command, args, {
  cwd: work, stdio: command === "openssl" ? "pipe" : "inherit"
})
exec("openssl", ["req", "-newkey", "rsa:2048", "-nodes", "-x509", "-days", "1", "-subj", "/CN=localhost",
                 "-addext", "subjectAltName=IP:127.0.0.1", "-keyout", "local.key", "-out", "local.pem"])
const server = createServer({
  key: readFileSync(join(work, "local.key")), cert: readFileSync(join(work, "local.pem"))
}, async socket => {
  try {
    socket.setEncoding("utf8")
    socket.setNoDelay(true)
    socket.write("* OK local fixture\r\n")
    let folder, buffer = ""
    for await (const chunk of socket) {
      buffer += chunk
      if (!buffer.endsWith("\r\n")) continue
      const line = buffer.slice(0, -2)
      buffer = ""
      let data = ""
      if (line.startsWith("B1 ")) {
        assert.equal(line, "B1 AUTHENTICATE XOAUTH2 " + auth)
      } else if (line === 'B2 LIST "" "*"') {
        data = '* LIST (\\All) "/" "All Mail"\r\n* LIST (\\Junk) "/" "Spam"\r\n* LIST (\\Trash) "/" "Trash"\r\n'
      } else if (line.startsWith("B3 ")) {
        folder = line.match(/^B3 EXAMINE "([^"]+)"$/)[1]
        data = "* " + folders.get(folder)[1] + " EXISTS\r\n* OK [UIDVALIDITY 9] ready\r\n"
      } else {
        const [, lo, hi] = line.match(/^B4 FETCH ([0-9]+):([0-9]+) \(X-GM-MSGID /)
        assert.ok(line.includes("BODY.PEEK[HEADER.FIELDS ("))
        assert.ok(+lo >= 1 && +hi <= folders.get(folder)[1] && hi - lo < 500)
        for (let seq = +lo; seq <= +hi; seq++) data += record(folder, seq)
      }
      data += line.slice(0, 2) + " OK done\r\n"
      await wait(latency + Math.ceil(Buffer.byteLength(data) * 1000 / bytesPerSecond))
      socket.write(data)
    }
  } catch (e) {
    if (e.code !== "ECONNRESET") throw e
  }
})
server.listen(0, "127.0.0.1")
await once(server, "listening")
try {
  const file = join(work, "native/gmail_imap.h")
  const code = readFileSync(file, "utf8")
  assert.ok(code.includes("https://imap.gmail.com:993/"))
  writeFileSync(file, code.replace("https://imap.gmail.com:993/", "https://127.0.0.1:" + server.address().port + "/")
    .replace("IMAP_OPT(CURLOPT_PROXY", 'IMAP_OPT(CURLOPT_CAINFO, "local.pem");\n    IMAP_OPT(CURLOPT_PROXY'))
  exec("blood", ["pkg", "fetch"])
  exec("blood", ["build", "--release", "--opt", "z", "-o", "measure-import"])
  mkdirSync(join(work, "mailbox"))
  console.error("Running a loopback replay with 250 ms per request and a 10 Mbit/s IMAP budget.")
  const child = spawn("./measure-import", ["--wire"], {
    cwd: work, stdio: "inherit", env: { ...process.env, BOLTMAIL_HOME: join(work, "mailbox") }
  })
  const [status] = await once(child, "exit")
  assert.equal(status, 0)
} finally {
  server.close()
}
