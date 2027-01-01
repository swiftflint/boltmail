<h1 align="center">
  <img src="assets/boltmail.png" width="96" alt=""><br>
  Boltmail: a fast, private desktop email client for Windows and Mac
</h1>

<p align="center">
  Gmail, Outlook, Microsoft 365 and any IMAP mailbox in one native app under 10 MB.<br>
  Your mail stays encrypted on your own computer.
</p>

<p align="center">
  <a href="../../releases"><b>Download for Windows or Mac</b></a> ·
  <a href="docs/getting-started.md">Getting started</a> ·
  <a href="docs/workflows.md">Keyboard shortcuts</a> ·
  <a href="docs/README.md">Documentation</a>
</p>

![Boltmail inbox with tabs for mail that needs a reply, priority mail, notifications, receipts and subscriptions](docs/boltmail-home.png)

Boltmail is a native email app for people who get a lot of mail. It opens quickly, works from the keyboard and keeps a local copy of your mailbox, so reading and searching work offline. If you are looking for a Superhuman alternative without a Boltmail account or a server in the middle, start here.

## Download

| Computer | File | Needs |
| --- | --- | --- |
| Windows | `Boltmail-windows-x86_64.exe` | 64-bit Windows, tested on Windows 11 |
| Mac | `Boltmail-macos-arm64.dmg` | Apple silicon, macOS 15 or later |
| Linux | [Build from source](docs/building.md) | x86-64 |

Get the files from [Releases](../../releases). These preview builds are not signed yet, so your computer warns you the first time:

- **Windows:** choose **More info**, then **Run anyway**.
- **Mac:** open **System Settings → Privacy & Security** and choose **Open Anyway**.

## Features

- **All your accounts in one app.** Connect Gmail, Outlook, Microsoft 365, Fastmail or any IMAP and SMTP server, and switch accounts with one shortcut.
- **An inbox that sorts itself.** Tabs separate mail that needs a reply, priority mail, notifications, receipts and newsletters.
- **Know who hasn't replied.** The Waiting list shows sent mail that nobody has answered, with a short follow-up ready to edit.
- **Send later, snooze, reminders and snippets.** All of them work without AI.
- **Calendar, deliveries and subscriptions.** See events, track parcels and unsubscribe from mailing lists without leaving the app.
- **Your choice of look.** Pick a design, a font, and light or dark mode in Settings.
- **Keyboard first.** Move, reply, archive and search without the mouse.

![Writing an email in Boltmail](docs/boltmail-compose.png)

## AI email assistant, only if you want it

AI is off until you turn it on. Connect OpenAI, Anthropic, Gemini or Apple Intelligence with your own key to draft replies, label mail and ask questions about your inbox.

Boltmail also has a built-in **MCP server**, so Claude, Codex, Antigravity and other local agents can search your mail. You choose what they may read, and nothing is sent, changed or deleted without your approval unless you turn review off. See [Integrations and privacy](docs/integrations.md).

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
