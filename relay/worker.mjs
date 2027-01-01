// The desktop never registers a message or uploads Google credentials,
// an address, a subject or a body. Existing single-owner v1 relays still work.
const encoder = new TextEncoder()
const lifetime = 30 * 86400
const opaque = /^[\w-]{43}$/
const pixel = Uint8Array.from(atob('R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7'), c => c.charCodeAt(0))
const headers = {
  'Cache-Control': 'private, no-store, max-age=0',
  'Referrer-Policy': 'no-referrer',
  'X-Content-Type-Options': 'nosniff'
}

function encode(bytes) {
  return btoa(String.fromCharCode(...new Uint8Array(bytes))).replaceAll('+', '-').replaceAll('/', '_').replace(/=+$/, '')
}

function decode(value) {
  if (typeof value !== 'string' || !opaque.test(value)) throw new Error('Invalid value')
  const bytes = Uint8Array.from(atob(value.replaceAll('-', '+').replaceAll('_', '/') + '='), c => c.charCodeAt(0))
  if (encode(bytes) !== value) throw new Error('Invalid encoding')
  return bytes
}

function secret(value) {
  return crypto.subtle.importKey('raw', decode(value), {name: 'HMAC', hash: 'SHA-256'}, false, ['sign', 'verify'])
}

async function sign(key, text) {
  return encode(await crypto.subtle.sign('HMAC', key, encoder.encode(text)))
}

function verify(key, text, mac) {
  return crypto.subtle.verify('HMAC', key, decode(mac), encoder.encode(text))
}

async function senderKey(env, sender) {
  decode(sender)
  return sign(await secret(env.MANAGED_KEY), `sender/v2/${sender}`)
}

function denied(status = 403) {
  return new Response(null, {status, headers})
}

// No credential database. Only the server chooses the random handle and
// only the setup response contains its key. A public handle cannot re-pair.
async function connect(env, body) {
  if (Object.keys(body).length !== 1) return denied()
  const {nonce} = body
  decode(nonce)
  if (!(await env.PAIR_LIMIT.limit({key: 'setup'})).success) return denied(429)
  const sender = encode(crypto.getRandomValues(new Uint8Array(32)))
  const key = await senderKey(env, sender)
  const proof = await sign(await secret(key), `connect/${nonce}/${sender}`)
  return Response.json({sender, key, proof}, {headers})
}

// Only a random revision lives in the regional edge cache. It never
// contains a message ID, open time or key. KV is authoritative for every
// positive result. An evicted or unavailable cache can only delay a check.
const readOptions = {cacheTtl: 30}
const maxQuiet = 30

async function activity(env, origin, sender) {
  if (!sender || !globalThis.caches?.default) return null
  const master = await secret(env.MANAGED_KEY)
  const tag = await sign(master, `activity/v2/${sender}`)
  return {master, path: `${origin}/.internal/${tag}`, cache: globalThis.caches.default}
}

async function notifyActivity(hint) {
  if (!hint) return
  const nonce = crypto.randomUUID()
  await hint.cache.put(hint.path, new Response(nonce, {headers: {'Cache-Control': 'max-age=90'}}))
}

async function revision(hint) {
  if (!hint) return null
  try {
    const response = await hint.cache.match(hint.path)
    return response ? await response.text() : ''
  } catch {
    return null
  }
}

// A short-lived proof is valid only for the exact sender, ordered IDs,
// revision and deadline. It is never extended without another KV read.
function quietProof(hint, epoch, sender, list, until) {
  return sign(hint.master, `quiet/v2/${sender}/${list}/${epoch}/${until}`)
}

async function waitForActivity(hint, epoch, signal, until) {
  // Finish below the desktop's 10s timeout. Cache lookups don't touch KV.
  const end = Math.min(until * 1000, Date.now() + 6000)
  for (let n = 0; n < 6 && Date.now() < end && !signal?.aborted; n++) {
    await new Promise(resolve => setTimeout(resolve, Math.min(950, end - Date.now())))
    const changed = await revision(hint)
    if (changed !== epoch) return changed
  }
  return epoch
}

async function record(env, path, now, origin) {
  const match = /^\/(o2?)\/(\d{10})\.(?:([\w-]{43})\.)?([\w-]{43})\.([\w-]{43})\.gif$/.exec(path)
  if (!match) return
  const [, version, sent, sender, id, mac] = match
  if ((version === 'o2') !== Boolean(sender)) return
  const expires = Number(sent) + lifetime
  // KV expirations must be at least one minute in the future.
  if (Number(sent) > now + 300 || expires <= now + 65) return
  const key = await secret(sender ? await senderKey(env, sender) : env.RECEIPT_KEY)
  if (!await verify(key, `open/${sent}/${id}`, mac)) return
  const name = sender ? `v2:${sender}:${id}` : id
  if (sender && !(await env.RELAY_LIMIT.limit({key: 'images'})).success) return
  if (await env.OPENS.get(name, readOptions) === null) {
    await env.OPENS.put(name, String(now), {expiration: expires})
    if (sender) await notifyActivity(await activity(env, origin, sender))
  }
}

async function readBody(request) {
  // A bounded reader also caps untrusted chunked bodies with no length.
  if (!request.body || !/^application\/json(?:;|$)/i.test(request.headers.get('Content-Type') || '')) return null
  const reader = request.body.getReader()
  const bytes = new Uint8Array(2048)
  let length = 0
  for (;;) {
    const {value, done} = await reader.read()
    if (done) break
    if (length + value.length > bytes.length) {
      await reader.cancel()
      return null
    }
    bytes.set(value, length)
    length += value.length
  }
  return JSON.parse(new TextDecoder().decode(bytes.subarray(0, length)))
}

async function check(env, now, body, managed, origin, signal) {
  const {query, mac, sender} = body
  if (typeof query !== 'string' || Object.keys(body).length !== (managed ? 3 : 2)) return denied()
  const parts = query.split('/')
  const [scope, stamp, nonce, list, previous] = parts
  const watching = managed && scope === 'watch' && parts.length === 5 && /^\d{10}\.[\w-]{43}$/.test(previous)
  if ((!watching && (parts.length !== 4 || scope !== 'check')) || !/^\d{10}$/.test(stamp) ||
      Math.abs(now - Number(stamp)) > 300 || !opaque.test(nonce)) return denied()
  const ids = list === '' ? [] : list.split(',')
  if ((watching && !ids.length) || ids.length > 32 || !ids.every(id => opaque.test(id)) || new Set(ids).size !== ids.length) return denied()
  const key = await secret(managed ? await senderKey(env, sender) : env.RECEIPT_KEY)
  if (!await verify(key, query, mac)) return denied()
  if (managed && !(await env.RELAY_LIMIT.limit({key: 'checks'})).success) return denied(429)
  const names = managed ? ids.map(id => `v2:${sender}:${id}`) : ids
  const hint = managed && ids.length ? await activity(env, origin, sender) : null
  let epoch = await revision(hint)
  let times, ticket
  if (watching && epoch !== null) {
    const [deadline, signature] = previous.split('.')
    const until = Number(deadline)
    if (now < until && until <= now + maxQuiet && signature === await quietProof(hint, epoch, sender, list, until)) {
      const updated = await waitForActivity(hint, epoch, signal, until)
      if (updated === epoch && Date.now() < until * 1000) {
        times = names.map(() => '0').join(',')
        ticket = previous
      }
      epoch = updated
    }
  }
  if (times === undefined) {
    const results = names.length ? await env.OPENS.get(names, readOptions) : new Map()
    times = names.map(name => results.get(name) || '0').join(',')
    if (epoch !== null && names.every(name => !results.get(name))) {
      const until = Math.floor(Date.now() / 1000) + maxQuiet
      ticket = `${until}.${await quietProof(hint, epoch, sender, list, until)}`
    }
  }
  const proof = await sign(key, `result/${query}/${times}`)
  return Response.json({times, proof, ticket}, {headers})
}

export default {
  async fetch(request, env, ctx) {
    const {origin, pathname, search} = new URL(request.url)
    const now = Math.floor(Date.now() / 1000)
    if (request.method === 'POST' && !search && ['/v1/check', '/v2/check', '/v2/connect'].includes(pathname)) {
      try {
        const body = await readBody(request)
        if (!body) return denied()
        if (pathname === '/v2/connect') return await connect(env, body)
        return await check(env, now, body, pathname === '/v2/check', origin, request.signal)
      } catch { return denied() }
    }
    if ((pathname.startsWith('/o/') || pathname.startsWith('/o2/')) && (request.method === 'GET' || request.method === 'HEAD')) {
      // Valid, expired, malformed and repeated loads all look identical.
      if (request.method === 'GET' && !search) ctx.waitUntil(record(env, pathname, now, origin).catch(() => {}))
      return new Response(request.method === 'GET' ? pixel : null,
        {headers: {...headers, 'Content-Type': 'image/gif', 'Content-Length': String(pixel.length)}})
    }
    return new Response(null, {status: 404, headers})
  }
}
