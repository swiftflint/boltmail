# Sync, offline cache and native reader

How Boltmail threads conversations, indexes large mailboxes, resumes interrupted syncs, stores encrypted offline data, and renders messages safely.

## Conversations

- Inbox, Sent, Favorites, Important, Archive, and labels group replies within the active account before pagination using [Gmail threads](https://developers.google.com/workspace/gmail/api/guides/threads) and reply headers.
- For Duck.com relays with missing references, Boltmail also matches on correspondent, distinctive subject, reply markers, and a seven-day window. Older cached headers update locally, while reply addresses and Gmail thread IDs stay intact.
- Search, Drafts, Scheduled mail, Spam, and Trash show individual results.
- Conversations share one subject with the newest email at the bottom. Opening a thread expands the selected message, the latest reply, and unread mail without marking other messages read until you visit them. Click earlier messages to expand in place, click the message count beside the subject to fold/expand all, or use **[** / **]**, **Return** (fold selected), **Shift+Return** (expand/collapse all), and **Esc** (return to mailbox).
- Nearby expanded messages load from the local cache first. Each reply arrow targets that exact message, **Show quoted text** reveals previous replies, and the actions menu offers **Show original layout** when a separate HTML version exists.

## Drafts and folder cleanup

Open a saved draft to edit it. Boltmail downloads remote attachments before opening the editor. If a download fails, the saved draft stays intact. The composer supports up to eight files totaling 25 MB.

Hover over a draft and click the trash icon to delete it. The trash icon above the list clears saved drafts or empties Trash or Spam. Open drafts and queued sends stay protected. Check the account and count before confirming. Boltmail checks the folder again and excludes new arrivals. IMAP servers must support deleting individual UIDs safely.

In chat, try “Empty my bin”, “Clear my drafts” or “Move this email to the folder Projects”. Review and confirm the action in Boltmail.

## First sync and large accounts

With local caching enabled, keep Boltmail open and signed in. Verified accounts continue indexing when you switch mailboxes. One additional index worker rotates among inactive accounts. It uses the same bulk Gmail header reads as the selected account when the grant permits them. When a provider asks Boltmail to slow down, affected reads wait and resume automatically. Check the result of a failed send or edit before trying again.

Calendar sync starts with the current view and upcoming events. Boltmail fills an encrypted cache of visible calendars, including selected holidays, from ten years ago through ten years ahead. Cached dates appear while the app refreshes them. Calendar checks the current quarter first and then requests up to a year at a time. It keeps completed quarters on disk and preserves the current page and progress when you switch accounts. Dates that have never synced need a connection. IMAP accounts need CalDAV for server calendars.

- **Fast unlock:** On large accounts, Mail opens as soon as the first Inbox page arrives (up to 35 recent messages). If Inbox is empty, the first available page from another folder unlocks Mail. Older messages, Drafts, Sent, Spam, and Trash continue syncing while you read, compose, or use Calendar. Folder counts and page ranges reflect messages already on this device.
- **Batching for 90+ messages:** The first Inbox request fetches up to 5 full messages plus headers for the rest of the page. Boltmail then reads headers in batches of up to 256 and checks for gaps. When using the Gmail API, it requests up to 50 headers per batch and paces itself to the available [Gmail quota](https://developers.google.com/workspace/gmail/api/guides/quotas).
- **Thread sharing and body downloads:** Three or more missing messages in one conversation share a thread request during indexing. Opening any indexed message fetches its body immediately ahead of the queue. Once the index finishes (**All folders ready**), Boltmail downloads remaining bodies while idle—grouping adjacent replies in the same header block and retrying missing replies individually. Both passes resume from disk when caching is enabled.

## Progress and automatic indexing

- **Sidebar progress:** Displays synced count, percentage, and an ETA that updates as batches arrive (including the final gap check). With caching enabled, forecasts reuse saved progress and recent speeds across restarts. Click **−** to move progress beside Refresh (compact windows do this automatically).
- **IMAP + Gmail API indexing:** Boltmail reads up to 256 headers per request from All Mail, Spam, and Trash over a dedicated IMAP connection, cross-checking Gmail's ID list to catch hidden or missing messages, and falls back to the Gmail API if IMAP is unavailable. Background mail and contact indexing uses measured CPU time to pace batches while giving priority to opening and sending mail.
- **Updating older permissions:** Existing accounts with narrower scopes keep syncing. To upgrade permissions without signing out, choose **Settings → Privacy → Google access → Reconnect**. Quitting mid-batch preserves the first unfinished range; explicit permission changes always take precedence.

## Re-index, quit and resume

- **Quit and resume:** With a saved sign-in and default local cache, quit normally and reopen to continue. Each completed batch publishes the updated index and unfinished Gmail IDs atomically, retaining the previous encrypted index segment until committed. Existing caches upgrade in place (older builds cannot read upgraded indexes).
- **Rate limits and recovery:** Temporary failures and [Gmail rate limits](https://developers.google.com/workspace/gmail/api/guides/quotas) trigger [retries without repeating completed work](https://developers.google.com/workspace/gmail/api/guides/handle-errors). If a page token or Gmail history ID expires, Boltmail re-checks message IDs, fills gaps, and prunes missing IDs only after the final page—keeping your saved inbox usable throughout.
- **Signing back in:** Re-verifying the same Google account (checked by both account ID and verified address) resumes a partial index or catches up from its saved history ID. A separate device key protects the signed-out index catalog; signed-out accounts never sync in the background.
- **Re-index on demand:** Choose **Settings → General → Mail index → Re-index** to rebuild the local copy from Gmail. It verifies your connection first, leaves drafts, queued sends, settings, and mail on Google intact, and replaces downloaded local mail.

## Offline mail

- Boltmail keeps up to **512 headers** in its working set, storing the index, header blocks, supported message bodies, and import checkpoints in encrypted local files.
- New arrivals include their bodies; label changes on existing messages fetch metadata only.
- With caching disabled or in a session-only login, Boltmail holds the index and headers in memory for that session and fetches bodies on demand.

## The native reader

- **Rich layout & newsletters:** Preserves headings, emphasis, links, inline artwork, and supported newsletter tables, buttons, and cards. Neutral backgrounds, borders, and text adapt to light/dark mode; colored panels keep sender colors while low-contrast links adjust automatically. Choose **More → Simplify layout** for a text-first view. Tall posters scroll at reading width and adjacent newsletter panels keep their own links.
- **Code and diffs:** HTML code blocks and fenced plain text preserve indentation and line numbers; diffs distinguish additions, removals, and hunk headers. Expand long blocks in place or copy the entire source while folded.
- **Highlights:** Opens with a summary or clickable local excerpts matching the message's language (clear language mismatches fall back to local excerpts). Click the header to fold. Recognized share links and GitHub notification footers render as compact actions.
- **Attachment previews:** Click a file card or embedded attachment to preview it (use arrow keys to switch files, **Esc** to close; works before sending too).
  - **All desktops:** PNG, JPEG, and short text previews.
  - **macOS additional formats:** First page of PDF, HEIC, GIF, AVIF, and WebP supported by the system.
  - **Limits:** Up to **6 MiB** for previews and the first **8 KiB** of text; larger files use the download control. See [Mail safety](integrations.md#mail-safety) for full image format and decode budget details.
- **Remote images & response limits:** Embedded pictures are reused and non-inline parts fetch on demand. Remote HTTPS images load automatically for ordinary mail unless you disable **Settings → Privacy → Load remote images** (flagged messages always require **Show images**; requests omit Google credentials, though senders may still observe the fetch). Messages exceeding the **16 MiB** response limit may show only a header—use **Open in Gmail** for original HTML, unsupported messages, or larger files.

## Local scheduling caveat

Scheduled mail, snoozes, reminders, and background checks run locally on your device. Keep Boltmail open and your computer awake for timed sends; missed sends wait for review. Test with a secondary account before relying on a build for critical mail.

## Related deep dives

- [Live Gmail updates and notifications](live-mail.md) — IMAP IDLE listener, multi-account polling, and optional Pub/Sub
- [Events from Gmail](events-from-gmail.md) — automatic local events from invitations, bookings, and Meet links
- [Profile photos](profile-photos.md) — Google contacts, public sender photos, and encrypted thumbnail caching
- [Intelligence](intelligence.md) — Apple Intelligence, local rules, API providers, and data privacy
- [Integrations and privacy](integrations.md) — deliveries, sent receipts, mail safety, and MCP agent tools
