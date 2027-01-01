<h1 align="center">
  <img src="assets/boltmail.png" width="96" alt=""><br>
  Boltmail: the email app your AI can actually use
</h1>

<p align="center">
  <b>A fast, private desktop email client for Windows and Mac, with a built-in MCP server and AI assistant.</b><br>
  Connect Claude, Codex or Antigravity to Gmail, Outlook and IMAP. You approve what they do.
</p>

<p align="center">
  <a href="../../releases/download/preview-1.0.0/Boltmail-windows-x86_64.exe"><b>Download for Windows</b></a> ·
  <a href="../../releases/download/preview-1.0.0/Boltmail-macos-arm64.dmg"><b>Download for Mac</b></a> ·
  <a href="docs/getting-started.md">Getting started</a> ·
  <a href="docs/workflows.md">Keyboard shortcuts</a> ·
  <a href="docs/README.md">Documentation</a>
</p>

![Boltmail inbox with tabs for mail that needs a reply, priority mail, notifications, receipts and subscriptions](docs/boltmail-home.png)

Ask Claude "who still hasn't replied to me?" and get the answer from your real inbox. Ask for a reply and it waits for your approval. Boltmail is a native desktop app under 10 MB that keeps your mail encrypted on your own computer, and it works just as well with AI turned off.

If you want a Superhuman alternative with no Boltmail account and no Boltmail server in the middle, start here.

**Jump to:** [Download](#download) · [MCP server](#mcp-server-for-claude-codex-and-other-ai-agents) · [AI assistant](#built-in-ai-assistant) · [All features](#all-features) · [Privacy](#private-by-design) · [FAQ](#faq)

## Download

| Computer | Download | Needs |
| --- | --- | --- |
| Windows | [**Boltmail for Windows (.exe)**](../../releases/download/preview-1.0.0/Boltmail-windows-x86_64.exe) | 64-bit Windows, tested on Windows 11 |
| Mac | [**Boltmail for Mac (.dmg)**](../../releases/download/preview-1.0.0/Boltmail-macos-arm64.dmg) | Apple silicon, macOS 15 or later |
| Linux | [Build from source](docs/building.md) | x86-64 |

All versions and checksums are on the [Releases page](../../releases). These preview builds are not signed yet, so your computer warns you the first time:

- **Windows:** choose **More info**, then **Run anyway**.
- **Mac:** open **System Settings → Privacy & Security** and choose **Open Anyway**.

## MCP server for Claude, Codex and other AI agents

Boltmail has a Model Context Protocol (MCP) server inside the app. Open **Settings → Agents**, choose **Connect**, and restart your AI client. There is no key to copy.

**Works with:** Claude Code, the Claude desktop app on Windows, Codex, Antigravity, Grok Build, Prime Agent and Pi. Other MCP clients can connect with a local key.

Your agent gets 30 tools:

| It can | Examples to ask |
| --- | --- |
| Search and read mail | "Find the invoice from March" · "Summarize this conversation" |
| See what needs attention | "Who hasn't replied in 5 days?" · "What did I promise to send?" |
| Write mail | "Draft a reply saying Friday works" · "Forward this to Priya" |
| Tidy the inbox | "Archive these newsletters" · "Snooze this until Monday" · "Move this to Receipts" |
| Use your calendar | "When am I free tomorrow?" · "Move the review to 3 PM" · "Accept the invitation" |
| Track parcels | "What is arriving today?" |

**You stay in control:**

- Access is off until you turn it on.
- Message text, Sent and Drafts each need their own permission.
- Sending, deleting and calendar changes wait for your approval, unless you turn on **Run without review**.
- Security codes and risky mail are left out of search results.

Read the [MCP guide](docs/integrations.md#connect-a-local-mcp-client).

## Built-in AI assistant

Use OpenAI, Google Gemini or Anthropic with your own API key, Apple Intelligence on supported Macs, or a connected desktop agent.

- **Ask Boltmail** (`Ctrl+J` or `⌘J`): ask about a conversation, find mail or check your day. Answers link to the original messages.
- **Draft for me** (`Ctrl+D` or `⌘D`): get a suggested reply that follows your tone.
- **Draft 10 replies:** prepare answers to the most important mail in one go. Only you can send them.
- **Highlights:** a short summary at the top of a message.
- **Labels:** sort mail by what it is. Local rules do this without any AI.

See [what is shared with each provider](docs/intelligence.md#data-sent-for-each-request).

## All features

### Inbox

- Tabs for **Needs reply**, **Priority**, **Notifications**, **Receipts** and **Subscriptions**
- Several Gmail, Outlook and IMAP accounts, with shortcuts to switch between them
- Conversations you can preview without marking them read
- Quick Find (`Ctrl+K` or `⌘K`) across mail, calendar and deliveries
- Copy a sign-in code straight from the message list
- Archive, star, label, snooze and undo from the keyboard

### Writing

- Reply beside the original message, or in a full tab
- Send later, and eight seconds to undo any send
- Snippets that fill in the person's first name or today's date
- Drag and drop up to 8 attachments, 25 MB in total

![Writing an email in Boltmail](docs/boltmail-compose.png)

### Follow-ups

- **Waiting** lists people who haven't answered you
- **Remind me if nobody replies** after 1, 3, 7 or 14 days
- **Promises** finds commitments such as "I'll send the contract on Friday"

### Calendar

- Day, week, month and agenda views
- Drag to create or move events, add guests and add Google Meet
- Answer invitations without leaving the app
- Events found in your mail, such as bookings

![Week view of the Boltmail calendar with a delivery slot](docs/boltmail-calendar.png)

### Deliveries and subscriptions

- Parcels from your order emails, with the expected day in your calendar
- Paid plans with monthly and yearly costs
- Mailing lists by sender, with mute and unsubscribe

![Paid plans found in billing emails, with monthly and yearly costs](docs/boltmail-subscriptions.png)

### Make it yours

- Eight designs: Boltmail, Paper, High contrast, Graphite, Voltage, Aurora, Forest and Ocean, each in light and dark
- Accent colors, and any installed font for the app and for your mail
- Shortcuts you can change, and optional sounds

## Private by design

- Your mail index, drafts and cache are encrypted on your computer. The key stays in your system's credential vault.
- Boltmail connects directly to your mail provider. There is no Boltmail server between you and your mail.
- For Gmail and Outlook you use your own sign-in client, so no shared credentials ship with the app.

## Set up your mailbox

1. Open Boltmail and choose **Google** ([guide](docs/google-setup.md)), **Microsoft** ([guide](docs/outlook.md)) or **Other mailbox** ([guide](docs/custom-mail.md)).
2. Sign in. Recent mail appears first, and older mail loads in the background.
3. To look around without an account, start the app with `--demo`.

## FAQ

**Does Boltmail work with Gmail and Outlook?**
Yes. It also supports Microsoft 365, Fastmail with an app password, and any mailbox with IMAP and SMTP.

**Can I use Boltmail with Claude or Codex?**
Yes. Boltmail has a built-in MCP server. Connect your client in **Settings → Agents** and choose what it may read.

**Do I need AI to use it?**
No. AI and agent access are both off until you turn them on.

**Does it work offline?**
Yes. You can read and search the mail already stored on your computer.

**Can Boltmail read my email?**
No. Your mail goes between your computer and your provider. If you turn on an AI service, the text you ask it about goes to that service.

**Do I have to keep it open for Send later?**
Yes. Scheduled mail, snoozes and reminders run on your computer.

## Documentation

Boltmail's documentation is split into focused guides inside [`docs/`](docs/README.md):

### Setup & Accounts

| Guide | Summary |
| --- | --- |
| [Getting started](docs/getting-started.md) | macOS `--setup`, Keychain signing identity across updates, offline demo, and macOS polish |
| [Google OAuth setup](docs/google-setup.md) | Personal Desktop OAuth client, JSON import, all 8 OAuth scopes, and Auth Platform branding |
| [Test with your own accounts](docs/testing-accounts.md) | Connect real Gmail, Outlook and IMAP accounts, with a checklist to run before launch |
| [Accounts & local storage](docs/accounts.md) | Multiple Google accounts, switcher shortcuts, sign-out behavior, and macOS disk usage |

### Using Boltmail

| Guide | Summary |
| --- | --- |
| [Workflows & shortcuts](docs/workflows.md) | Inbox, conversations, compose & attachments, Calendar, Deliveries, Subscriptions, appearance, and shortcuts |
| [Events from Gmail](docs/events-from-gmail.md) | Local calendar events from verified invitations, bookings, and dated Google Meet links |
| [Interaction sounds](docs/interaction-sounds.md) | Ruido audio feedback bank, platform playback, and regenerating sound assets |

### Sync, Privacy & Reader

| Guide | Summary |
| --- | --- |
| [Sync, offline cache & reader](docs/sync-and-reading.md) | Threading, large-mailbox indexing, resume/recovery, native HTML reader, code/diffs, and attachment previews |
| [Live Gmail updates](docs/live-mail.md) | Automatic IMAP IDLE listener, multi-account polling, desktop notifications, and optional Pub/Sub |
| [Profile photos](docs/profile-photos.md) | Google Contacts, public sender lookups, company logos, and encrypted thumbnail caching |

### Intelligence & Integrations

| Guide | Summary |
| --- | --- |
| [Intelligence](docs/intelligence.md) | Ask Boltmail (**⌘J**), Draft for me (**⌘D**), automatic labeling, Apple Intelligence, and data sharing |
| [Integrations & privacy](docs/integrations.md) | Parcel deliveries & Shippo, sent receipt timelines, mail safety, and local MCP agent clients |
| [Open-tracking relay](relay/README.md) | Automatic self-hosted Cloudflare Worker relay for optional open tracking |

### Building & Verification

| Guide | Summary |
| --- | --- |
| [Building & verification](docs/building.md) | Direct `blood` checks, packaging for macOS, Linux (with PGO), and Windows, and asset hygiene |
| [Performance requirements](docs/performance.md) | CPU, memory, background pacing, and the 10 MB bundle budget |
| [Desktop releases](docs/releases.md) | Check for updates, restart later, sign packages and publish from a version tag |
| [Testing this build](docs/testing.md) | Smoke tests, large-mailbox replay, interaction latency, and release checks |

## Notes

- **Local scheduling:** Scheduled mail, snoozes, reminders, and background checks run locally on your device—keep Boltmail open and your computer awake for timed sends. Missed sends wait for review.
- **Test first:** Try a test Google account before relying on a build for critical mail.

## License

Boltmail is released under the [MIT License](LICENSE). The bundled fonts, icons and sound library keep their own licenses, which are included next to them.
