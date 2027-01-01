# Open tracking

Turn on **Settings → Privacy → Open tracking** or **Track opens** in the composer. Both switches control the same account on this device. Boltmail handles setup in the background. You do not need a URL, key, Cloudflare account or additional Google permission.

Tracking adds a transparent 1×1 image to the HTML version. It adds no footer or attachment and leaves plain text unchanged. In **Sent**, select the status mark to see the evidence. **Opened** means the image loaded. A proxy or scanner can load it automatically. Image blocking can hide an open. A group message has one shared signal. An image load cannot identify a reader or prove inbox placement.

Switching off forgets the local key, stops checks and leaves queued mail untracked. Already sent images may still load until their 30-day expiration. Enabling again starts a separate history for new signals. Previously observed events remain in the encrypted Sent history when caching is enabled. A saved custom connection keeps working until switched off. Re-enabling uses the built-in service.

## How setup works

- The app sends a fresh random challenge over HTTPS. The Worker generates a random sender handle and derives a unique signing key using the Cloudflare-only `MANAGED_KEY`. It never allows a client to select or reclaim a handle. The setup response is marked `no-store`.
- Boltmail checks the proof for this activation, then saves the key and handle in an encrypted, account-bound file. Session-only accounts keep them in memory. The app drops canceled or stale responses.
- Sending creates a signed URL locally, with no relay call on the send path. It contains the public handle, a random per-message identifier, send time and signature. The handle can link messages from that activation. No mailbox, address, subject, body, attachment or Google token is sent to the relay.
- A valid image GET can store a timestamp under that handle and message ID in KV. HEAD requests do not count. The Worker stores no IP address, user agent or fingerprint. Cloudflare processes network metadata. Keep request logging disabled.
- The app automatically checks recent sends, visible Sent items and the current sent message in signed batches of up to 32. Checks slow down as messages age and stop on an open, reply, display report, failure or expiry. After an hour, only visible messages are checked. Public image signatures cannot authenticate a lookup. The server verifies each check against the sender's key, and the client verifies the response against its original query. The device clock should agree with the service within five minutes. [KV propagation](https://developers.cloudflare.com/kv/api/write-key-value-pairs/) and concurrent requests can affect the observed time.

## Live checks on Workers Free

The Worker uses [one placement hint](https://developers.cloudflare.com/workers/configuration/placement/) so that writes and checks normally run near the same Cloudflare location. The region name in the config selects a location. There is no AWS account, Durable Object, second database or persistent socket. Placement is a hint, and a load can take longer to appear during a Cloudflare routing change.

An authenticated check that finds no opens can issue a ticket valid for up to 30 seconds. It binds that sender, that exact list of IDs, the deadline and a random activity marker. The desktop can use it for a short HTTPS wait. The Worker checks its [regional cache](https://developers.cloudflare.com/workers/runtime-apis/cache/) about once a second during that wait. A new valid image load writes its timestamp to KV, then changes the marker. The marker contains no message data and expires after 90 seconds. A change, an expired ticket or a cache error sends the check back to KV. Only a KV result can supply an open time. Repeated idle checks cannot extend the ticket.

The [KV free allocation](https://developers.cloudflare.com/kv/platform/pricing/) counts each key in a batch as a read. For older messages in Sent, Boltmail checks the rows in view, rounded out to groups of four. Scrolling past a few messages does not recheck rows that are already up to date. A stable batch can reuse a verified empty result without another KV read per message during the wait. [Worker request limits](https://developers.cloudflare.com/workers/platform/pricing/) still apply. The image is served independently of storage. Rate limiting or quota exhaustion can delay checks or prevent a load from being recorded.

## Run a separate service for a fork

This section is for maintainers. The public service address is the only deployment setting in the client. Never put a Worker secret in source, the desktop build, a command-line argument or a support log.

Use Node 22 and Wrangler 4 in this directory. The following creates a public Worker and a KV namespace in your Cloudflare account. Usage charges can apply.

```sh
cp wrangler.example.toml wrangler.toml
npx wrangler@4 login
npx wrangler@4 kv namespace create boltmail-opens
```

Append the following binding to your local `wrangler.toml`, substituting the reported namespace ID.

```toml
[[kv_namespaces]]
binding = "OPENS"
id = "PASTE_YOUR_NAMESPACE_ID_HERE"
```

Choose account-unique numeric IDs for the [rate limit bindings](https://developers.cloudflare.com/workers/runtime-apis/bindings/rate-limit/). They bound setup, signed checks and image access per Cloudflare location without tracking visitor IPs. These limits are approximate. Monitor usage independently. Confirm `OPENS`, `PAIR_LIMIT` and `RELAY_LIMIT` in the dry run.

```sh
node --test worker.test.mjs
npx wrangler@4 deploy --dry-run
```

For a **new deployment only**, generate a random secret in a private temporary directory outside the checkout. This uploads it as a [Worker secret](https://developers.cloudflare.com/workers/configuration/secrets/) without printing it.

```sh
(
  set -eu
  umask 077
  tmp=$(mktemp -d "$HOME/.boltmail-deploy.XXXXXXXX")
  trap 'rm -f "$tmp/secret.json"; rmdir "$tmp"' EXIT
  node -e "process.stdout.write(JSON.stringify({MANAGED_KEY:require('node:crypto').randomBytes(32).toString('base64url')}))" > "$tmp/secret.json"
  npx wrangler@4 deploy --secrets-file "$tmp/secret.json"
)
```

Use `npx wrangler@4 deploy` for updates. Preserve `MANAGED_KEY` and the KV binding. Changing the secret invalidates existing keys and image signatures. A legacy deployment can retain its independent `RECEIPT_KEY` for existing v1 connections. New deployments need only `MANAGED_KEY`.

Run the live check with the printed HTTPS origin. It provisions two temporary senders, verifies isolation, fetches one synthetic GIF and checks a HEAD-only control. Its single KV record expires in about ten minutes. It never sends mail or uses a Google account.

```sh
node verify.mjs https://your-worker.your-subdomain.workers.dev --managed --watch
```

Omit `--watch` to test an older deployment without live waits. For an existing v1 setup, omit both flags and pipe the legacy key to standard input from a private file. The root path intentionally returns 404.

For a fork, replace the public origin in [the client](../src/google/receipt_relay.blood), [the native transport allowlist](../native/network.c) and the associated [relay tests](worker.test.mjs). Review your privacy disclosures before shipping. Keep `wrangler.toml` and local keys out of Git.
