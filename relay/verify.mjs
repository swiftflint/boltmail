// Exercise a deployed relay with random, short-lived test identifiers.
// The managed flow needs only an origin. For v1, read the key via stdin.
import assert from 'node:assert/strict'
import {createHmac, randomBytes} from 'node:crypto'
import {readFileSync} from 'node:fs'
import {setTimeout as delay} from 'node:timers/promises'

const origin = process.argv[2]
const managed = process.argv[3] === '--managed'
const live = managed && process.argv[4] === '--watch'
if (!origin || !origin.startsWith('https://') || new URL(origin).origin !== origin || (!managed && process.stdin.isTTY)) {
  throw Error('Usage: node verify.mjs https://your-relay.example --managed (or pipe a legacy key via stdin)')
}
const now = () => Math.floor(Date.now() / 1000)
const random = () => randomBytes(32).toString('base64url')
const request = (path, options) => fetch(origin + path, {redirect: 'error', signal: AbortSignal.timeout(12000), ...options})

function credentials(encoded, sender) {
  const key = Buffer.from(encoded, 'base64url')
  if (key.length !== 32 || key.toString('base64url') !== encoded) throw Error('Invalid relay key format')
  return {sender, mac: text => createHmac('sha256', key).update(text).digest('base64url')}
}

async function pair() {
  const nonce = random()
  const response = await request('/v2/connect', {
    method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify({nonce})
  })
  assert.equal(response.status, 200, 'Automatic setup failed')
  assert.match(response.headers.get('Cache-Control') || '', /no-store/)
  const {sender, key, proof} = await response.json()
  assert.match(sender, /^[\w-]{43}$/)
  const account = credentials(key, sender)
  assert.ok(proof === account.mac(`connect/${nonce}/${sender}`), 'Invalid setup proof')
  return account
}

const primary = managed ? await pair() : credentials(readFileSync(0, 'utf8').trim())
const secondary = managed ? await pair() : null
if (managed) assert.ok(secondary.sender !== primary.sender)

let ticket
async function check(ids, authorized = true, {sender, mac} = primary, previous) {
  const query = `${previous ? 'watch' : 'check'}/${now()}/${random()}/${ids.join(',')}${previous ? '/' + previous : ''}`
  const response = await request(managed ? '/v2/check' : '/v1/check', {
    method: 'POST', headers: {'Content-Type': 'application/json; charset=utf-8'},
    body: JSON.stringify({sender, query, mac: authorized ? mac(query) : (managed ? secondary.mac(query) : random())})
  })
  if (!authorized) {
    assert.equal(response.status, 403, 'Invalid signatures must be rejected')
    return
  }
  assert.equal(response.status, 200, 'Signed check failed. Verify the origin, key and system time.')
  const {times, proof, ticket: next} = await response.json()
  if (live && sender === primary.sender) ticket = next
  assert.ok(proof === mac(`result/${query}/${times}`), 'Unexpected response signature')
  const stamps = times === '' ? [] : times.split(',').map(Number)
  assert.equal(stamps.length, ids.length)
  return stamps
}

await check([], false)
await check([])
console.log('Connected. The relay verified the sender and rejected an invalid signature.')

const id = random(), control = random()
const start = now()
// Expire the one synthetic record after ten minutes, not thirty days.
const stamp = start - 30 * 86400 + 600
const prefix = managed ? `/o2/${stamp}.${primary.sender}` : `/o/${stamp}`
const path = token => `${prefix}.${token}.${primary.mac(`open/${stamp}/${token}`)}.gif`
assert.equal((await request(path(control), {method: 'HEAD'})).status, 200)
assert.deepEqual(await check([control, id]), [0, 0])
let pending
if (live) {
  assert.match(ticket || '', /^\d{10}\.[\w-]{43}$/, 'Relay did not offer live updates')
  const before = ticket
  const started = Date.now()
  assert.deepEqual(await check([control, id], true, primary, before), [0, 0])
  assert.equal(ticket, before, 'An idle check should reuse the original deadline')
  assert.ok(Date.now() - started >= 4000, 'An idle check returned immediately')
  pending = check([control, id], true, primary, ticket)
  await delay(500)
}
const loadedAt = Date.now()
const image = await request(path(id))
assert.equal(image.status, 200)
assert.equal(image.headers.get('Content-Type'), 'image/gif')
assert.match(image.headers.get('Cache-Control') || '', /no-store/)
const gif = Buffer.from(await image.arrayBuffer())
assert.equal(gif.subarray(0, 6).toString(), 'GIF89a')
assert.equal(gif.readUInt16LE(6), 1)
assert.equal(gif.readUInt16LE(8), 1)

// Allow for KV propagation between edges. A HEAD must never record an open.
let opened = 0
if (pending) {
  const [unopened, loaded] = await pending
  assert.equal(unopened, 0)
  assert.ok(loaded > 0, 'The live wait missed the image load')
  opened = loaded
  console.log(`The active check observed a synthetic load in ${Date.now() - loadedAt} ms.`)
}
for (const seconds of [1, 2, 4, 8, 15, 30, 15]) {
  if (opened) break
  await delay(seconds * 1000)
  const [unopened, loaded] = await check([control, id])
  assert.equal(unopened, 0)
  if (loaded) { opened = loaded; break }
}
assert.ok(Number.isInteger(opened) && opened >= start - 300 && opened <= now() + 300, 'No valid open recorded')
if (managed) {
  await check([id], false)
  assert.deepEqual(await check([id], true, secondary), [0])
  console.log('The second sender could neither authenticate as the first nor see its open.')
}
console.log('One synthetic image load appeared in the signed status check. The HEAD-only control stayed unopened.')
