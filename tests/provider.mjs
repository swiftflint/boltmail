// File and socket fixtures only. No account data or service tokens from the host.
import { createHash } from "node:crypto"
import assert from "node:assert/strict"

export const address = "alex@example.test"
const encode = value => Buffer.from(value).toString("base64url")

export class Fixture {
  accounts = new Map()
  names = new Map([[address, "Alex Morgan"], ["maya@example.test","Maya Chen"], ["jules@example.test","Jules Park"]])
  vault = [Buffer.alloc(0), Buffer.alloc(0), Buffer.from(JSON.stringify({
    client: { id: "fixture-test.apps.googleusercontent.com", secret: "test-only", personal: true }, contacts: true,
  }))]
  requests = []
  contacts = 0
  history = 0
  uploads = []

  seen(email, suffix) {
    return this.requests.some(r => r.email === email && r.path.endsWith(suffix))
  }

  attach(child) {
    this.serve(child.stdio[3]).catch(e => { this.failure = e })
    this.serve(child.stdio[4]).catch(e => { this.failure = e })
    child.stdio[5].on("error", () => {})
    child.stdio[5].on("data", () => {})
    this.idle = child.stdio[5]
  }

  async serve(stream) {
    const input = stream[Symbol.asyncIterator]()
    let chunk = Buffer.alloc(0)
    async function read(n) {
      const field = Buffer.allocUnsafe(n)
      let at = 0
      while (at < n) {
        if (!chunk.length) {
          const next = await input.next()
          if (next.done) return null
          chunk = next.value
        }
        const take = Math.min(chunk.length, n-at)
        chunk.copy(field, at, 0, take)
        chunk = chunk.subarray(take)
        at += take
      }
      return field
    }
    try {
      for (;;) {
        const header = await read(24)
        if (!header) return
        const kind = header.readUInt32LE(0), values = []
        for (let i=4; i<24; i+=4) {
          const n = header.readUInt32LE(i)
          assert(n < 64 << 20)
          const data = await read(n)
          if (data === null) return
          values.push(data)
        }
        let status, response
        if (kind >= 100 && kind < 109) {
          const slot = Math.floor((kind - 100) / 3), op = (kind - 100) % 3
          if (!op) {
            response = this.vault[slot]
            status = response.length
          } else {
            this.vault[slot] = op === 1 ? values[2] : Buffer.alloc(0)
            response = Buffer.alloc(0)
            status = 1
          }
        } else {
          const [method, raw, body, token, etag] = values.map(v => v.toString())
          const url = new URL(raw)
          const query = Object.fromEntries(url.searchParams)
          const email = this.accounts.get(token)
          const call = { kind, method, path: url.pathname, email, query }
          this.requests.push(call)
          ;[status, response] = await this.reply({ ...call, body, token, etag })
        }
        if (!Buffer.isBuffer(response)) response = Buffer.from(typeof response === "string" ? response : JSON.stringify(response))
        const reply = Buffer.alloc(8)
        reply.writeInt32LE(status)
        reply.writeUInt32LE(response.length,4)
        stream.write(reply)
        if (response.length) stream.write(response)
      }
    } catch (error) {
      if (!["ECONNRESET","EPIPE","ERR_STREAM_PREMATURE_CLOSE"].includes(error.code)) {
        this.failure = error
        stream.destroy()
      }
    }
  }

  message(email, id = "a123", full = true) {
    const draft = id === "d123"
    const subject = draft ? "Draft" : "Weekend pages for " + this.names.get(email)
    const text = "The new sample pages are ready for review."
    const headers = [
      { name:"From", value: draft ? email : "Jamie <jamie@studio.test>" },
      { name:"To", value:email }, { name:"Subject", value:subject },
      { name:"Message-ID", value:"<" + id + "@studio.test>" },
    ]
    const html = this.html && !draft
    const content = html ? "<html><body><p>" + text + "</p>" + "<p>Example</p>".repeat(Math.floor(this.html*1024/14)) + "</body></html>" : text
    let payload = { headers, mimeType: html ? "text/html" : "text/plain" }
    if (full) {
      payload.body = { size: content.length, data: encode(content) }
      if (this.download && !draft) {
        delete payload.headers
        payload = { headers, mimeType:"multipart/mixed", parts: [payload, {
          mimeType:"application/octet-stream", filename:"proof.bin", body: { size:this.download.length, attachmentId:"att" },
        }] }
      }
    }
    return { id, threadId:"t"+id, snippet:text, labelIds:draft ? ["DRAFT"] : ["INBOX","UNREAD"],
      internalDate: String(Date.now() - (id.startsWith("h") ? (Number(id.slice(1))+1)*900000 : 0)), payload }
  }

  reply({ kind, method, path, body, email, token, query }) {
    if (path === "/token") {
      const form = Object.fromEntries(new URLSearchParams(body))
      if (form.grant_type === "authorization_code") {
        const { email, params } = this.authorization
        assert.equal(createHash("sha256").update(form.code_verifier).digest("base64url"), params.get("code_challenge"))
        assert.equal(form.redirect_uri, params.get("redirect_uri"))
        assert.equal(form.code, "fixture-code")
        const id = this.accounts.size + 1
        this.accounts.set("access-"+id, email)
        this.accounts.set("refresh-"+id, email)
        return [200, { access_token:"access-"+id, refresh_token:"refresh-"+id, expires_in:3600, scope:params.get("scope") }]
      }
      assert(this.accounts.has(form.refresh_token))
      return [200, { access_token:form.refresh_token.replace("refresh-","access-"), expires_in:3600 }]
    }
    if (kind === 11) return [503,""]
    if (kind === 17 || kind === 18 || kind === 19) return [404,""]
    if (path === "/v1/userinfo")
      return [200, { email, sub:"subject-"+email.split("@")[0], name:this.names.get(email), email_verified:true }]
    if (path === "/v1/people/me/connections") {
      assert(!query.fields.includes("totalSize"))
      const offset = Number(query.pageToken ?? 0)
      const n = Math.min(this.contacts - offset, Number(query.pageSize))
      const connections = Array.from({ length:n }, (_, i) => ({
        names:[{displayName:"Studio contact "+(offset+i)}], emailAddresses:[{value:"person"+(offset+i)+"@studio.example.test"}],
      }))
      return [200,{ connections, totalItems:this.contacts, nextPageToken:offset+n<this.contacts ? String(offset+n) : "" }]
    }
    if (path === "/v1/otherContacts") {
      assert(query.fields.includes("totalSize") && !query.fields.includes("totalItems"))
      return [200,{ totalSize:1, otherContacts:[{ names:[{displayName:"Maya Chen"}], emailAddresses:[{value:"maya@studio.test"}] }] }]
    }
    if (path.endsWith("/profile")) return [200,{ emailAddress:email, historyId:"101", messagesTotal:1 }]
    if (path.endsWith("/calendarList")) return [200,{ items:[{
      id:email, primary:true, accessRole:"owner", selected:true, summary:email, timeZone:"Etc/UTC",
    }] }]
    if (path.endsWith("/labels")) return [200,{ labels:[{ id:"INBOX",name:"INBOX",type:"system" }] }]
    if (path.endsWith("/drafts") && method === "GET") return [200,{ drafts:[] }]
    if (path.endsWith("/events")) return [200,{ items:[] }]
    if (path.endsWith("/history")) {
      if (!this.history) return [200,{ historyId:query.startHistoryId ?? "101" }]
      const messagesAdded = Array.from({ length:this.history }, (_,i) => ({ message:{ id:"h"+i } }))
      this.history = 0
      return [200,{ historyId:"702", history:[{ id:"702",messagesAdded }] }]
    }
    if (path.endsWith("/messages")) {
      const messages = !query.q || query.q==="in:inbox" ? [{ id:"a123",threadId:"ta123" }] : []
      return [200,{ messages, resultSizeEstimate:messages.length }]
    }
    if (path === "/batch") {
      const rows = [...body.matchAll(/messages\/([a-z0-9]+)\?format=(\w+)/g)].map(([,id,format]) =>
        "--fixture\r\nContent-Type: application/http\r\n\r\nHTTP/1.1 200 OK\r\n\r\n" +
        JSON.stringify(this.message(email,id,format==="full")) + "\r\n")
      assert(rows.length > 0)
      return [200,rows.join("") + "--fixture--\r\n"]
    }
    if (kind===7 && this.download) return [200,{ size:this.download.length, data:encode(this.download) }]
    if (path.endsWith("/drafts") && method === "POST") {
      const mime = body.match(/Content-Type: message\/rfc822[^\n]*\r?\n\r?\n([\s\S]*?)\r?\n--boltmail_upload_01/i)
      this.uploads.push(mime?.[1] ?? body)
      return [200,{id:"draft123",message:{id:"d123"}}]
    }
    if (path.endsWith("/threads/ta123")) return [200,{ id:"ta123",messages:[this.message(email)] }]
    if (path.endsWith("/modify")) return [200, { labelIds:["INBOX"] }]
    const message = path.match(/\/messages\/([a-z0-9]+)$/)
    if (message) return [200,this.message(email,message[1])]
    return [404,""]
  }
}
