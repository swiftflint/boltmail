# Profile photos

Boltmail uses the profile photo and display name returned by [Google sign-in](https://developers.google.com/identity/openid-connect/openid-connect). The verified email in the profile response must match the connected Gmail account. If an older connection lacks profile access, reconnect it from Settings → Privacy → Google Contacts.

## Google contacts

Enable the [People API](https://console.cloud.google.com/apis/library/people.googleapis.com) alongside Gmail and Calendar in your Google Cloud project. Before signing in, use **Privacy & permissions → Google Contacts** to turn this off. The reconnect sheet also offers this choice. Signing in without the contacts scopes still requests your own profile.

The optional read-only permissions are `contacts.readonly` and `contacts.other.readonly`. Boltmail requests only names, email addresses and photo fields for [saved contacts](https://developers.google.com/people/api/rest/v1/people.connections/list) and [other contacts](https://developers.google.com/people/api/rest/v1/otherContacts/list). Boltmail matches addresses locally. Saved contacts take precedence over Other Contacts, including for people without a photo. Compose and Ask AI share this directory. The Google sync uses pages of up to 1,000 people per source and gives those pages priority over image requests. The sidebar counts people returned by Google, while the composer searches distinct email addresses. People without an email still count toward sync progress.

Open contact sync details to see saved contacts and Other Contacts separately. Google reports `totalItems` for saved contacts and `totalSize` for Other Contacts. **Retry** or Return resumes interrupted sources at their last saved page. Boltmail waits for Google's retry deadline after rate limiting. A rejected request pauses the affected source so it won't run in a loop.

With the encrypted offline cache enabled, each account keeps its own pages of names, addresses and continuation cursors. The first pages become available while later ones load. An interrupted sync resumes at each source’s first missing page, even if mail is already up to date. A completed directory is available on restart and remains searchable during the next refresh after six hours. Session-only sign-ins and accounts with local caching disabled keep the directory in memory. Turning off Google Contacts or the offline cache, or signing out, removes the stored pages. Suggestions drawn from your own mail can still appear after you turn off Google Contacts.

For incoming mail, Boltmail requires a passing sender authentication result before showing the associated photo or brand. It ignores default People API images and never uses message-body images as sender portraits. The reader’s one-message image permission is independent of portrait settings. A picture is a visual aid. It cannot establish who wrote a message.

Google does not provide a photo for every address. A verified sender without an available photo gets a matching local company logo where possible and otherwise their initials.

## Public lookups

New accounts start with both lookups enabled. **Settings → Privacy** remembers each account’s choices, including previously disabled lookups.

**Public sender photos** lets Boltmail send a SHA-256 hash of a verified sender’s normalized address to [Gravatar](https://docs.gravatar.com/sdk/images/). A hash can still identify someone. The request asks for general-audience photos and a 404 response when there is no image.

**Company logos** lets Boltmail fill in missing brand images. Local marks, including GitHub Support, Stripe and Dodo Payments, work offline with either setting off. Boltmail matches exact domains and their subdomains. In Sent it matches the first recipient. With Company logos enabled, Boltmail can send a missing domain from mail or subscriptions to [Favicon.im](https://favicon.im/api). This can reveal a relationship with a service. Lookups omit the email address, subject and message. A cached icon can be reused across senders at the same domain. Unsupported, missing or oversized images fall back to initials.

If you configure `BOLTMAIL_LOGO_TOKEN` with a [Logo.dev publishable key](https://www.logo.dev/products/logo-api), the Public sender photos option also allows a missing sender domain to be sent to Logo.dev. This configuration disables the separate Favicon.im lookup. Consult your plan’s attribution and usage terms before distribution. The built-in marks are available offline.

All image requests use a separate HTTPS worker without Google credentials, cookies or redirects. Only supported image hosts can receive them. JPEG and PNG responses are limited to 128 KiB and 512 × 512 pixels before cropping. Images and contact information are excluded from the MCP interface.

## Photos for existing mail

When you reopen a saved account or enable a lookup, Boltmail checks the headers of previously indexed mail in the background. This includes unread and archived messages. It leaves message bodies and read status alone. It skips spam, trash, drafts, scheduled mail, suspicious links and unverified incoming senders. Sent mail can use a contact photo or a company logo. Recipient addresses never go to Gravatar.

Visible messages get priority. The background pass reads one page at a time and shares one image worker with the rest of the app. It stops when the thumbnail cache is full or the account has 4,096 recent misses. Messages you open can still request missing images. The encrypted index remembers a missing public image for up to a day, so reopening the app does not repeat those requests. Temporary network failures can retry on the next launch.

## Local storage

With the offline cache enabled, each normalized 64 × 64 thumbnail is encrypted separately using the account’s local storage key. The encrypted index stores the account name, lookup keys and up to 4,096 temporary records of missing images. Raw provider URLs, source files and contact lists are never written to the index. The app keeps up to 1,024 thumbnails on disk and 48 native images in its working set. Missing or corrupt files are treated as cache misses.

A failed directory request leaves previously cached photos available. Disabling a photo source removes its associated thumbnails. Turning off the encrypted cache clears stored thumbnails. Signing out clears the local files and the native image cache. Session-only connections have no persistent photo cache.
