import assert from 'node:assert/strict'
import {createHmac, randomBytes} from 'node:crypto'
import test from 'node:test'
import worker from './worker.mjs'

const stamp = () => Math.floor(Date.now() / 1000)
const random = () => randomBytes(32).toString('base64url')
const key = random()
const mac = text => createHmac('sha256', Buffer.from(key, 'base64url')).update(text).digest('base64url')
const url = (id, time = stamp()) => `/o/${time}.${id}.${mac(`open/${time}/${id}`)}.gif`
const origin = 'https://receipts.test'

function fixture(limited = false) {
  const limits = {limit: async () => ({success: !limited})}
  const env = {RECEIPT_KEY: key, MANAGED_KEY: random(), PAIR_LIMIT: limits, RELAY_LIMIT: limits}
  const values = new Map(), writes = [], reads = []
  const OPENS = {
    async get(ids) {
      reads.push(ids)
      if (Array.isArray(ids)) return new Map(ids.map(id => [id, values.get(id) ?? null]))
      return values.get(ids) ?? null
    },
    async put(id, value, options) {
      writes.push({id, value, options})
      values.set(id, value)
    }
  }
  async function send(path, options) {
    const work = []
    const reply = await worker.fetch(new Request(origin + path, options), {...env, OPENS}, {waitUntil(job) { work.push(job) }})
    await Promise.all(work)
    return reply
  }
  function check(query, signature = mac(query)) {
    return send('/v1/check', {method: 'POST', headers: {'Content-Type': 'application/json; charset=utf-8'},
      body: JSON.stringify({query, mac: signature})})
  }
  const post = (path, body) => send(path, {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify(body)})
  return {send, check, post, writes, reads, env}
}

test('verification works before sending, lookup is ordered and only one approximate time is retained', async () => {
  const {send, check, writes, reads} = fixture()
  const setup = `check/${stamp()}/${random()}/`
  assert.deepEqual(await (await check(setup)).json(), {times: '', proof: mac(`result/${setup}/`)})
  assert.equal(reads.length, 0)
  const id = random(), start = stamp() - 86400
  const path = url(id, start)
  const first = await send(path)
  assert.equal(first.status, 200)
  assert.equal(first.headers.get('Content-Type'), 'image/gif')
  assert.match(first.headers.get('Cache-Control'), /no-store/)
  assert.equal(first.headers.get('Set-Cookie'), null)
  const bytes = Buffer.from(await first.arrayBuffer())
  assert.equal(bytes.subarray(0, 6).toString(), 'GIF89a')
  assert.equal(bytes.readUInt16LE(6), 1)
  assert.equal(bytes.readUInt16LE(8), 1)
  await send(path)
  assert.equal(writes.length, 1)
  const when = writes[0].value
  assert.ok(Math.abs(Number(when) - stamp()) <= 2)
  assert.deepEqual(writes, [{id, value: when, options: {expiration: start + 30 * 86400}}])
  const query = `check/${stamp()}/${random()}/${random()},${id}`
  const times = `0,${when}`
  assert.deepEqual(await (await check(query)).json(), {times, proof: mac(`result/${query}/${times}`)})
})

test('HEAD, malformed, tampered, future and expired GETs never touch storage', async () => {
  const {send, reads} = fixture()
  const id = random(), path = url(id)
  const head = await send(path, {method: 'HEAD'})
  assert.equal(head.status, 200)
  assert.equal((await head.arrayBuffer()).byteLength, 0)
  for (const bad of [path.replace(id, random()), path + '?bypass=1', '/o/invalid.gif', url(id, stamp() + 600),
      url(id, stamp() - 30 * 86400)]) {
    const answer = await send(bad)
    assert.equal(answer.status, 200)
    assert.equal(answer.headers.get('Content-Type'), 'image/gif')
  }
  assert.equal(reads.length, 0)
})

test('a recipient cannot query status with the public image signature', async () => {
  const {check, send, reads} = fixture()
  const id = random(), now = stamp(), query = `check/${now}/${random()}/${id}`
  assert.equal((await check(query, mac(`open/${now}/${id}`))).status, 403)
  assert.equal((await check(query, random())).status, 403)
  for (const bad of [query + ',' + id, query.replace(now, now - 900), query.replace('check', 'open'),
      query.replace(id, '<bad>'), query + ',' + Array.from({length: 32}, random).join(','), 'x'.repeat(2500)]) {
    assert.equal((await check(bad)).status, 403)
  }
  assert.equal((await send('/v1/check')).status, 404)
  assert.equal(reads.length, 0)
})

async function pair(post, nonce = random()) {
  const response = await post('/v2/connect', {nonce})
  assert.equal(response.status, 200)
  assert.match(response.headers.get('Cache-Control'), /no-store/)
  assert.equal(response.headers.get('Set-Cookie'), null)
  const {sender, key, proof} = await response.json()
  for (const token of [sender, key]) assert.equal(Buffer.from(token, 'base64url').toString('base64url'), token)
  const sign = text => createHmac('sha256', Buffer.from(key, 'base64url')).update(text).digest('base64url')
  assert.equal(proof, sign(`connect/${nonce}/${sender}`))
  const url = (id, time = stamp()) => `/o2/${time}.${sender}.${id}.${sign(`open/${time}/${id}`)}.gif`
  const status = async ids => {
    const query = `check/${stamp()}/${random()}/${ids.join(',')}`
    const response = await post('/v2/check', {sender, query, mac: sign(query)})
    assert.equal(response.status, 200)
    const {times, proof} = await response.json()
    assert.equal(proof, sign(`result/${query}/${times}`))
    return times.split(',').map(Number)
  }
  return {sender, key, sign, url, status}
}

test('setup issues fresh anonymous credentials, never reissues a chosen handle and stores no account data', async () => {
  const {send, post, reads, writes, env} = fixture()
  const nonce = random()
  const first = await pair(post, nonce), second = await pair(post, nonce)
  assert.notEqual(first.sender, second.sender)
  assert.notEqual(first.key, second.key)
  for (const secret of [env.MANAGED_KEY, env.RECEIPT_KEY]) assert.notEqual(first.key, secret)
  assert.equal((await send('/v2/connect')).status, 404)
  for (const bad of [{nonce, sender: first.sender}, {nonce, key: random()}, {nonce: 'too short'}, {nonce: 'x'.repeat(2500)}, {}]) {
    assert.equal((await post('/v2/connect', bad)).status, 403)
  }
  assert.equal((await fixture(true).post('/v2/connect', {nonce})).status, 429)
  assert.deepEqual([reads.length, writes.length], [0, 0])
})

test('two managed senders and v1 cannot read or write each other’s signal, even with identical message IDs', async () => {
  const {send, post, check, writes, reads} = fixture()
  const a = await pair(post), b = await pair(post)
  const id = random(), time = stamp()
  const path = a.url(id, time)
  assert.ok(!path.includes(a.key))
  assert.equal((await send(path, {method: 'HEAD'})).status, 200)
  for (const bad of [path.replace(a.sender, b.sender), path.replace('/o2/', '/o/'), path.replace(id, random()),
      path.replace(a.sender + '.', ''), path + '?x', a.url(id, time + 900), a.url(id, time - 30 * 86400)]) {
    assert.equal((await send(bad)).headers.get('Content-Type'), 'image/gif')
  }
  const query = `check/${time}/${random()}/${id}`
  for (const signature of [b.sign(query), mac(query), a.sign(`open/${time}/${id}`)]) {
    assert.equal((await post('/v2/check', {sender: a.sender, query, mac: signature})).status, 403)
  }
  assert.equal((await check(query, a.sign(query))).status, 403)
  assert.equal((await post('/v2/check', {query, mac: mac(query)})).status, 403)
  assert.equal(reads.length, 0)
  assert.equal((await send(path)).status, 200)
  await send(path)
  assert.equal(writes.length, 1)
  assert.equal(writes[0].options.expiration, time + 30 * 86400)
  const ids = [...Array.from({length: 31}, random), id]
  assert.deepEqual(await a.status(ids), [...Array(31).fill(0), Number(writes[0].value)])
  assert.deepEqual(await b.status([id]), [0])
  assert.equal((await (await check(query)).json()).times, '0')
  await send(b.url(id))
  assert.equal(writes.length, 2)
  assert.ok((await b.status([id]))[0] > 0)
})

test('a throttled relay skips KV access and always returns the same image', async () => {
  const {post, send, writes, reads, env} = fixture()
  const a = await pair(post)
  env.RELAY_LIMIT = {limit: async () => ({success: false})}
  const id = random(), query = `check/${stamp()}/${random()}/${id}`
  const gif = await send(a.url(id))
  assert.deepEqual(await gif.arrayBuffer(), await (await send('/o2/invalid.gif')).arrayBuffer())
  assert.equal((await post('/v2/check', {sender: a.sender, query, mac: a.sign(query)})).status, 429)
  assert.deepEqual([reads.length, writes.length], [0, 0])
})

function edge(t) {
  const values = new Map()
  const previous = globalThis.caches
  const cache = {
    async match(url) {
      return values.has(url) ? new Response(values.get(url)) : undefined
    },
    async put(url, response) {
      assert.equal(response.headers.get('Cache-Control'), 'max-age=90')
      values.set(url, await response.text())
    }
  }
  globalThis.caches = {default: cache}
  t.after(() => {
    if (previous) globalThis.caches = previous
    else delete globalThis.caches
  })
  return {values, cache}
}

async function observe(post, account, ids, ticket) {
  const query = `${ticket ? 'watch' : 'check'}/${stamp()}/${random()}/${ids.join(',')}${ticket ? '/' + ticket : ''}`
  const response = await post('/v2/check', {sender: account.sender, query, mac: account.sign(query)})
  assert.equal(response.status, 200)
  const status = await response.json()
  assert.equal(status.proof, account.sign(`result/${query}/${status.times}`))
  return status
}

test('live wait reuses an empty batch without extending its deadline or rereading 32 KV keys', async t => {
  const {values} = edge(t)
  const {post, reads, writes} = fixture()
  const a = await pair(post)
  const ids = Array.from({length: 32}, random)
  const first = await observe(post, a, ids)
  assert.match(first.ticket, /^\d{10}\.[\w-]{43}$/)
  assert.ok(Number(first.ticket.split('.')[0]) <= stamp() + 30)
  const second = await observe(post, a, ids, first.ticket)
  assert.equal(second.times, Array(32).fill('0').join(','))
  assert.equal(second.ticket, first.ticket)
  assert.equal(reads.length, 1)
  assert.equal(writes.length, 0)
  assert.equal(values.size, 0)
})

test('one valid load wakes an outstanding check, with KV as the only source of open times', async t => {
  const {values, cache} = edge(t)
  const {post, send, writes, reads} = fixture()
  const a = await pair(post)
  const ids = [random(), random()]
  const first = await observe(post, a, ids)
  const started = Promise.withResolvers()
  const original = cache.match
  cache.match = async url => {
    const response = await original(url)
    started.resolve()
    return response
  }
  const waiting = observe(post, a, ids, first.ticket)
  await started.promise
  await send(a.url(ids[0]), {method: 'HEAD'})
  assert.equal(values.size, 0)
  await send(a.url(ids[1]))
  const status = await waiting
  assert.equal(status.times, '0,' + writes[0].value)
  assert.equal(status.ticket, undefined)
  assert.equal(values.size, 1)
  assert.equal(writes.length, 1)
  assert.equal(reads.length, 3)
  const [[url, value]] = values
  const cached = JSON.stringify([url, value])
  for (const raw of [...ids, a.key, a.sender, writes[0].value]) assert.ok(!cached.includes(raw))
  assert.equal((await send(new URL(url).pathname)).status, 404)
  await send(a.url(ids[1]))
  assert.equal(writes.length, 1)
  assert.equal(values.get(url), value)
})

test('changed IDs, senders, expiry, cache outages and invalid tickets fall back to a real lookup', async t => {
  const {cache} = edge(t)
  const {post, reads, send} = fixture()
  const a = await pair(post), b = await pair(post)
  const ids = [random(), random()]
  const {ticket} = await observe(post, a, ids)
  await observe(post, b, ids, ticket)
  await observe(post, a, ids.toReversed(), ticket)
  await observe(post, a, ids, `${stamp() - 1}.${random()}`)
  await observe(post, a, ids, `${stamp() + 20}.${random()}`)
  assert.equal(reads.length, 5)
  cache.match = cache.put = async () => { throw Error('unavailable') }
  await send(a.url(ids[0]))
  const fallback = await observe(post, a, ids, ticket)
  assert.ok(Number(fallback.times.split(',')[0]) > 0)
  assert.equal(fallback.ticket, undefined)
  const before = reads.length
  const invalid = `watch/${stamp()}/${random()}/${ids.join(',')}/${ticket}`
  assert.equal((await post('/v2/check', {sender: a.sender, query: invalid, mac: b.sign(invalid)})).status, 403)
  assert.equal(reads.length, before)
})
