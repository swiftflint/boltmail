# Boltmail Documentation

Boltmail is a fast, private desktop email app for Gmail, Outlook and IMAP, with an AI assistant and a built-in MCP server for Claude, Codex and other agents. Each guide focuses on one subsystem so you can jump straight to what you need.

## Setup & Accounts

| Guide | What it covers |
| --- | --- |
| [Getting started](getting-started.md) | macOS installation, `--setup`, Keychain signing identity, offline demo mode, and macOS UX polish |
| [Microsoft setup](outlook.md) | Outlook, Microsoft 365 and delegated Graph permissions |
| [Custom mail setup](custom-mail.md) | IMAP, SMTP, Nightmail, CalDAV and CardDAV |
| [Google OAuth setup](google-setup.md) | Creating your Desktop OAuth client, importing JSON, all 8 OAuth scopes, and Auth Platform branding |
| [Test with your own accounts](testing-accounts.md) | Connecting real Gmail, Outlook and IMAP accounts, with a checklist to run before launch |
| [Accounts & local storage](accounts.md) | Adding and switching multiple Google accounts, keyboard shortcuts, sign-out behavior, and macOS disk usage |

## Using Boltmail

| Guide | What it covers |
| --- | --- |
| [Workflows & shortcuts](workflows.md) | Inbox, conversations, composing, attachments, Calendar, Deliveries, Review, Subscriptions, appearance, and shortcuts |
| [Events from Gmail](events-from-gmail.md) | Automatic local events from invitations, confirmed bookings, and dated Meet links |
| [Interaction sounds](interaction-sounds.md) | Ruido audio feedback bank, platform playback, and regenerating sound assets |

## Sync, Privacy & Reader

| Guide | What it covers |
| --- | --- |
| [Sync, offline cache & reader](sync-and-reading.md) | Threading, large-mailbox batching, IMAP + Gmail API indexing, resume/recovery, native reader, and attachment previews |
| [Live Gmail updates](live-mail.md) | Automatic IMAP IDLE listener, multi-account polling, desktop notifications, and optional Cloud Pub/Sub |
| [Profile photos](profile-photos.md) | Google Contacts, public sender lookups, encrypted thumbnail cache, and local storage |

## Intelligence & Integrations

| Guide | What it covers |
| --- | --- |
| [Intelligence](intelligence.md) | Ask Boltmail (`⌘J`), Draft for me (`⌘D`), automatic labeling, Apple Intelligence, API keys, and data sharing |
| [Integrations & privacy](integrations.md) | Parcel deliveries & Shippo, sent receipt timelines, mail safety, and connecting local MCP agents |
| [Open-tracking relay](../relay/README.md) | Self-hosted Cloudflare Worker relay for optional open tracking |

## Building & Verification

| Guide | What it covers |
| --- | --- |
| [Building & verification](building.md) | Build architecture, `blood` checks, and packaging for macOS, Linux (with PGO), and Windows |
| [Performance requirements](performance.md) | CPU, memory, background pacing, and the 10 MB bundle budget |
| [Desktop releases and updates](releases.md) | Automatic checks, installation, signing and the three-platform release workflow |
| [Testing this build](testing.md) | Smoke tests, multi-account & large-mailbox replay, latency benchmarks, and release checks |
