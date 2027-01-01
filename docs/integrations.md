# Integrations and privacy

## Deliveries

Boltmail reads [parcel markup](https://developers.google.com/workspace/gmail/markup/reference/parcel-delivery), product lines, delivery dates and tracking references from Gmail. In **Settings → General**, turn on **Detect deliveries** to include new shipments. The background search checks up to 256 matching messages from the last 60 days. Each account keeps shipping details from up to 256 messages. Boltmail checks the local cache first and preserves read status.

A shop and courier can use different names for the same waybill. If the identifiers differ, Boltmail looks for a distinctive product, compatible dates and a unique match between authenticated senders. Conflicting tracking numbers stay separate. If another purchase makes a product match ambiguous, Boltmail can separate the shipments again.

Open **Deliveries** and select an order. Press **T** to see its tracking details. The calendar icon jumps to the expected date in Boltmail. A date without a time appears in the all-day row and leaves the day free for meetings. A new estimate moves the entry. Delivered or cancelled parcels leave the schedule. The **Deliveries** checkbox controls visibility. These entries stay local and create no Google Calendar invitations.

**Rescheduled** marks the latest confirmed change to the delivery day or time window. A new window replaces the old one in Calendar. If the courier confirms a change without giving a new date, Boltmail removes the old entry and shows **Awaiting a new date**. A link offering to reschedule leaves the date alone. With [Shippo tracking](https://docs.goshippo.com/tracking/tracking), **Reschedule needed** means the courier is asking you to choose a slot.

**Cancelled** and **Returned** end the timeline at the last known shipping step and move the parcel to Past orders. A failed attempt keeps the order in progress. If a parcel arrives without a confirmation email, choose **Mark delivered** in tracking details. **Undo** restores the latest status from the source messages. Both actions affect only this account in Boltmail.

Amazon Logistics updates come from email. **Open Amazon** goes to the merchant for account-specific details. Boltmail does not scrape your Amazon account or provide a live driver location.

For extra tracking, supply a [Shippo API token](https://docs.goshippo.com/guides/endpoint-quick-reference/) in `BOLTMAIL_SHIPPO_TOKEN` and launch the app from that environment. Keep the token out of Git and shell history. In the tracking card, turn on **Check with Shippo** and confirm the specific shipment. This shares its carrier and tracking number with Shippo. The app checks every ten minutes while running. Supported carrier codes are UPS, USPS, FedEx, DHL Express, DHL eCommerce, PostNL, Canada Post and Royal Mail. Coverage and charges depend on the provider. You can turn checks off per order or stop tracking in Privacy.

To use terminal environment variables on a Mac, quit the existing instance and launch the executable directly from the project directory.

```sh
./dist/Boltmail.app/Contents/MacOS/boltmail
```

## Sent mail and receipts

Open **Sent** and click the mark on a message, or select its status in the reader. Gmail acceptance immediately shows **Sent**. Delivery, opens and replies appear in the panel as they arrive. No model guesses a delivery or read status.

| Status | Evidence |
| --- | --- |
| Sent | [Gmail accepted the send](https://developers.google.com/workspace/gmail/api/reference/rest/v1/users.messages/send), or the email is already in Gmail Sent. |
| Delivered, Delayed or Bounced | An authenticated, matching [delivery status report](https://www.rfc-editor.org/rfc/rfc3464.html) from a recognized mail server. A server may never send one. |
| Opened | The tracking image loaded. Some mail apps preload images. |
| Read receipt | Only older sends from previous builds may still receive a [display notification](https://www.rfc-editor.org/rfc/rfc8098.html). |
| Replied | A matching, authenticated reply came from the recipient. Automatic responses are excluded where detected. |

Turn on **Track opens** in the composer or **Settings → Privacy → Open tracking**. Both switches control the same account on this device. [Setup](../relay/README.md) runs in the background. No URL or key is required. Once connected, new messages, replies, forwards and scheduled mail use the same setting. Boltmail sends no receipt request. Drafts and undone sends have no live image. If setup is still pending when mail goes out, the message goes out untracked.

The HTML version includes a transparent 1×1 tracking image. Both versions keep the text you wrote, without an extra footer. A group message uses one shared image and cannot identify the opener. Delivery reports and matching replies require a single recipient. [Apple Mail Privacy Protection](https://support.apple.com/en-asia/guide/mail/mlhlp1205/mac), image proxies and scanners can cause a load without a person opening the mail. Blocked images can hide a real open. Use tracking only with appropriate permission.

No signal establishes inbox placement or that someone read the text. Boltmail keeps evidence for up to 1,024 recent sends from this device. The history is encrypted on disk when caching is enabled. Boltmail checks new sends automatically while the app is running, including when you switch folders or apps. It slows down over the first hour, then checks older pending messages when you view them in Sent or the reader for up to 30 days. Both views update in place. Connection errors retry automatically. Turning tracking off removes the saved key, stops checks and disables tracking for queued mail. Previously sent images can still register loads until they expire. Switching on again creates a fresh key.

## Mail safety

- The reader uses selectable native text, keeps inline HTTPS links and previews their actual host. A bounded native renderer interprets presentation attributes, inline styles and simple stylesheet rules. It keeps table cells, section colors, image dimensions, cards, buttons and type hierarchy. It ignores external stylesheets, scripts, frames, positioning, remote fonts and CSS image URLs. Complex selectors and responsive rules can differ from a browser. Use **More → Simplify layout** to read the same text without the design. Messages with link mismatches, failed authentication or Spam status use the simplified reader. Sender authentication, link mismatches, private rules and feedback inform the local junk review. Treat suspicious mail cautiously even if its sender has an avatar.
- Embedded PNG and JPEG images can display automatically. Gmail may supply the bytes through its attachments API. Remote images load by default when you open ordinary messages. Turn off **Settings → Privacy → Load remote images** to require confirmation. Likely spam, mail in Spam and suspicious messages still require **Show images**. A request can disclose the IP address and open time, including through a unique link. Boltmail sends no Google credentials, cookies or referrer, refuses redirects and filters private destinations. Manual permission expires when you leave the message.
- Wide newsletter artwork is centered. Adjacent slices retain their separate links, and tall posters scroll with the message. GIF uses the first frame on macOS and Windows. WebP is available through ImageIO on macOS and the system libwebp on Linux. macOS can also show AVIF when supported by ImageIO. Unsupported linked images fall back to their captions.
- Previews accept up to 32 images per message and 2 MiB per compressed image. Decoding runs off the window thread with dimension limits. Each new image reserves room for the rest. Decoded surfaces share a 1.5 megapixel budget and are released when you leave the message. Larger attachments remain available through the download action or Gmail.
- **Subscriptions → Paid plans** checks authenticated billing emails on this device. Each service shows its newest notice. Select it to read the email. A receipt records a past payment. Only explicit dates in supported notices can show a future renewal. Detection uses English billing phrases and can miss unrecognized, ambiguous, or unsigned mail. Plans with the same service name and provider share one card. The arrows or `[` and `]` page through saved results locally. The two tabs remember their positions independently. Check the provider for current billing status. **Manage** opens an official destination such as [YouTube memberships](https://www.youtube.com/paid_memberships) or [Apple’s iCloud+ guide](https://support.apple.com/en-us/108318) after confirmation. Apple and Google Play purchases use the [Apple subscriptions page](https://support.apple.com/en-us/118428) and [Play subscriptions page](https://support.google.com/googleplay/answer/7018481?co=GENIE.Platform%3DDesktop&hl=en). [Spotify plans](https://support.spotify.com/us/article/cancel-premium/) use Spotify’s account page for direct billing. Prices are omitted when amounts conflict. Boltmail cannot change a paid plan.
- Recognized social sharing links appear as compact buttons. GitHub notification footers keep **Unsubscribe** and the source link. Click to inspect the destination before leaving Boltmail. Linked navigation images can use bundled icons. Other pictures can show initials, a caption or a link until you allow remote images.
- **Subscriptions → Mailing lists** groups publications by sending address and list identifier. Hover over a row to reveal the bell beside the sender and the available action in place of its message counts. Click the bell to move mail from that address into **Muted**, including other lists sharing the address. A crossed-out bell stays visible. Click it again to unmute. Both changes are local.
- **Unsubscribe** immediately sends a [one-click request](https://www.rfc-editor.org/rfc/rfc8058.html) to the authenticated list’s signed HTTPS address. The address can identify your subscription. The request contains no Google credentials. **Requested** means the service accepted the request. Past mail stays in your mailbox. For lists with only a regular web link, **Open site** shows the destination before opening it.
- Select rows on any page or use **Select all** across pages. The toolbar bell mutes all selected senders. Use the eye icon to review the destinations before unsubscribing. For multiple selections, **Unsubscribe** shows how many lists support one-click requests. Boltmail skips unsupported or changed links.
- **Settings → Privacy** controls mailbox caching, public sender lookups and other sharing. Public photo services are optional. [Sender photo details](profile-photos.md) explains what each service sees.
- Authorizing an agent to read data shares that data with its client. Review the client’s own network and retention settings.

## Connect a local MCP client

Open **Settings → Agents**. **Run without review** is off for each account, so you approve every change yourself. If you turn it on, authorized clients can send email, permanently delete messages and change calendar events without asking. You can set it before connecting a client.

Turn on **Local MCP access** and choose **Connect** beside an installed client. Restart the client to load its tools. Desktop pairing needs no key. Keep Boltmail running in the background. Only connect software you trust with this account. Its own model and network settings determine what it shares remotely.

Boltmail invokes the installed program’s user-level MCP command with a unique server name and the absolute path to this build. The client stores a registration ID. The desktop checks that ID, the local user, the relay executable and the registered launcher on each request. The shared agent key and provider API keys stay out of the setup command. Desktop pairing assumes a trusted local user account. It cannot isolate you from software that controls that account or replaces its installed programs.

| Client | Required command |
| --- | --- |
| [Claude Code](https://code.claude.com/docs/en/mcp) CLI, and the Claude desktop app on Windows | `claude mcp add --scope user --transport stdio` |
| [Codex](https://developers.openai.com/codex/mcp/) | `codex mcp add` |
| [Antigravity](https://antigravity.google/docs/mcp) app and CLI | `agy mcp add` |
| [Grok Build](https://docs.grok.com/build/features/mcp-servers) | `grok mcp add` |
| [Prime Agent](https://github.com/PrimeIntellect-ai/prime-agent) | `prime-agent mcp add` |
| [Pi](https://github.com/earendil-works/pi/blob/main/packages/coding-agent/docs/mcp.md) | `pi mcp add` with direct tool exposure |

If you paired Pi with an older build, disconnect and reconnect it once. Pi replaces its command line at startup. Boltmail now gives Pi a separate registration through its MCP environment during setup and checks it alongside the local process. Treat the Pi server configuration as private. Disconnecting Pi revokes that registration.

**Disconnect** immediately revokes the grant and withdraws its outstanding proposals, then asks the client to remove that one configuration. Turning off access revokes all registrations and the manual key. Saved drafts and queued mail stay under your control. If you quit before cleanup or move the application, remove any inactive `boltmail-…` entry in the client before reconnecting.

### Manual configuration

Use this route if the client launches through an unrecognized wrapper, if your OS restricts process identification, or if you run a Windows script shim without a native executable.

1. Keep Boltmail running. In **Settings → Agents**, enable **Local MCP access** and choose **Copy key**. A demo launched with `--demo` can use a temporary key and synthetic data.
2. In your client’s secret storage, configure the environment variable `BOLTMAIL_MCP_KEY` for the stdio process. Use an absolute command path. The example assumes a client that passes the environment variable through to its child process.
3. Start the server from the client. A normal process relays requests to the running app. Passing `--mcp --demo` instead runs a separate, isolated sample session.

```json
{
  "mcpServers": {
    "boltmail": {
      "command": "/Users/you/boltmail/dist/Boltmail.app/Contents/MacOS/boltmail",
      "args": ["--mcp"]
    }
  }
}
```

### Find and read mail

`mail_search` checks the current window and the entire encrypted local header index. Search by sender name, domain or subject, including quoted phrases, `from:`, `subject:`, `is:unread`, `in:archive`, `after:`, `before:` and negative terms. Use `mail_labels` for Gmail label IDs or `mail_categories` for local category IDs and pass the chosen ID as `label` or `category`. It returns at most 25 results per page. Pass `nextCursor` back as `cursor` with the same filters to continue. `indexComplete` tells you if older mail is still being indexed. `mail_thread` follows a message ID through its conversation.

`mail_get` returns metadata by default. **Include Sent and Drafts** grants access to those folders and their recipients. **Share message text** is separately opt-in and limited to cached mail you have opened. That grant enables `mail_highlights` to return existing summaries and excerpts and `mail_attachments` to return filenames, types and sizes. These tools do not download files, generate new summaries, fetch remote content or mark messages read. Some sensitive topics, junk, private events and verification codes are withheld. These filters cannot identify every sensitive message.

With **Include Sent and Drafts** enabled, `mail_get` and `mail_send_status` can include a `sentEvidence` object. It returns observed timestamps in Unix seconds for acceptance, a delivery report, an image load, a display receipt or a reply. Missing fields mean there is no matching evidence. The object omits tracking identifiers, recipient addresses and relay credentials.

Use `calendar_list` to search visible events by title, start date and number of days. It includes recently synced events outside the open view. Archive-only matches have `archived: true` and an empty handle. Refresh the date in Calendar before requesting an edit. Current events have temporary handles. The calendar ID, Meet URL, guest list and private events stay hidden. `delivery_list`, `today` and `available_times` use the same local cache.

`mail_waiting` lists sent mail that has had no reply for a number of days (5 by default). It needs **Include Sent and Drafts**. `mail_promises` lists open commitments and due dates. It returns the wording only for messages you have opened, with **Share message text** on.

### Run or review agent requests

**Run without review** applies to every MCP action, including tools named `propose_…`. Read permissions are separate. A result of `applied` means the local change is complete. A result of `queued` means Boltmail has accepted the work and the provider may still be processing it. Avoid resubmitting a queued request.

When the switch is off, changes return `pending`. In **Review → Agents**, decline the request or check its target and approve it. Mail and event requests open an editor where you send or save. For permanent deletion, confirm the account and count. Pending requests expire after 30 minutes or when Boltmail quits. Turning the switch on leaves earlier requests awaiting your decision.

With the switch on, the tools work as follows.

- `propose_category` changes the local category of one message. An explicit choice survives a model switch. The `automatic` value removes the override. Junk and security checks take precedence.
- `propose_label` adds or removes an existing Gmail label. It keeps the current folder. Boltmail verifies the label ID and name before applying the change.
- `propose_move` moves one message into an existing folder. Use `mail_labels` to find Gmail labels and Outlook or IMAP folders. In Gmail, moving applies the label and removes the message from Inbox.
- `propose_mail_change` can mark read or unread, star or unstar, set or clear importance, archive, return to Inbox, mark as spam or move to Trash.
- `propose_delete_draft` takes the message ID from `mail_search`. Both this request and `propose_clear_drafts` require **Include Sent and Drafts**.
- `propose_empty_trash` and `propose_empty_spam` permanently delete messages without exposing folder contents. Boltmail checks membership again before deleting. Open drafts and queued messages are protected.
- `propose_snooze` uses a future date and time in your device time zone. The message returns to the inbox when the snooze ends.
- `propose_draft` saves to Drafts. Use `mail_send` to send a new email with one address in `to`, plus `subject`, `body` and a unique `request_id`.
- `propose_reply` sends a reply in the original conversation. `propose_forward` sends a text-only forward of a previously opened message with text access. Neither tool includes attachments. Both accept a unique `request_id`. If omitted, identical calls share an ID for the session.
- Sends, replies and forwards have the usual eight-second **Undo** window. Check `mail_send_status` with the returned `request_id`. Only provider acceptance yields `sent`. Demo mode reports `simulated`. The app deduplicates outstanding requests and remembers up to 128 recent outcomes in memory. After restarting, revoking access or getting an unknown ID or `on_hold`, check Sent, Drafts and Scheduled before requesting another send.
- `propose_event` creates an event on a visible writable calendar. It can include guests, a location, notes and either an existing Meet link or `meet: "create"` on supported calendars. Guests receive invitations. `propose_reschedule` changes the time of an editable event. `propose_rsvp` sends the response to the organizer. Changes to an event invalidate its earlier handle.
