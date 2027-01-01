# Boltmail: build plan

An AI-native email client for Windows, macOS and Linux.

## Done
- [x] Compare documented features with the wish list and Superhuman

- [x] Rename to Boltmail (code, icons, packaging, docs)
- [x] No outside updater or open-tracking server
- [x] AI apps need approval before they send, delete or change events
- [x] Move to Blood 0.0.30, build the Windows app, pass the full test suite
- [x] Promises tab, plus `mail_waiting` and `mail_promises` for connected AI apps
- [x] Waiting tab: who has not replied, with a choice of days
- [x] Replies tab: drafts for the 10 most important emails, nothing sends by itself
- [x] Own layout: full-height colored sidebar, flat tabs, edge-to-edge page, mail in columns
- [x] Eight own designs in Settings: Boltmail, Paper, High contrast, Graphite, Voltage, Aurora, Forest, Ocean
- [x] Clear Windows text, sounds off by default, own logo

## Open
- [ ] Waiting, Replies and Promises across all accounts at once (each covers the open account today)
- [ ] Promises from the whole mail index, not only recent mail
- [ ] Ask pane: answer the six questions below
- [ ] Search by meaning
- [ ] Plain-language automation rules with approval
- [ ] Remote MCP for ChatGPT
- [x] Antigravity in Settings → Agents
- [ ] Superhuman gaps (checked against its site on 1 January 2027), in order:
  - [x] Snippets
  - [x] Split inbox tabs (six fixed groups)
  - [ ] Custom inbox tabs by sender, subject or AI label
  - [x] Reminder when nobody replies, with a drafted follow-up
  - [ ] Replies drafted ahead of time, in the user's own writing style
  - [ ] Auto-archive for low-priority mail
  - [ ] Booking links (free times can already be inserted)
  - [ ] Autocorrect and autocomplete
  - [ ] Web and phone apps, team comments and shared drafts, CRM links
- [x] Hidden until we have our own servers: update checks, open tracking, Fastmail browser sign-in (app password works instead)
- [x] Gravatar and Favicon.im lookups are off unless the user turns them on
- [ ] Before release: own updater address and signing key (`UPDATES_LIVE`), tracking relay, Fastmail client file (`FASTMAIL_BROWSER`), fill in `site/config.mjs`, have the privacy policy and terms checked, publish the website (`SITE` in `src/onboarding.blood`)
- [x] Name, art, icons, font, sounds, website and update key are all Boltmail's own
- [x] Own icon set (`tools/draw_icons.py`) and own font, Boltmail Sans (`tools/make_font.py`)
- [ ] Before release: MSIX package for the Microsoft Store (the Store signs it, so no certificate to buy). Check first that an account can be opened from our country
- [ ] Before release: test with real Gmail, Outlook and IMAP accounts (`docs/testing-accounts.md`)
- [ ] **Code rights.** Save the original author's written permission before any release. It should cover
      selling the app, changing the code and leaving out the credit.
- [x] **Stack.** Blood. Clang and Visual Studio are installed.

## Feature gap
Starting point column: from the docs and a keyword search of the source.

| Feature | Starting point | Superhuman (its site) | Boltmail target |
| --- | --- | --- | --- |
| AI inbox | Labels, summaries, junk score | Auto Labels, Split Inbox | Ranked by who needs you, with the reason shown |
| AI agent | Ask pane, one change per request | Organise, draft, send | Multi-step jobs with one approval screen |
| Batch replies | No, one draft at a time | Auto Drafts | "Draft replies to my 10 most important" |
| Follow-ups | Follow-up review list | Reminders if no reply | "Clients silent for 5 days" across accounts |
| Promises | Not found | Not advertised | Ledger of promises made and received, linked to the source email |
| Search | Keywords and filters | Not advertised | Keyword + meaning search, all accounts, on device |
| MCP | Local: Claude Code, Codex, Grok, Prime Agent, Pi | Business plan and up | Any MCP client, local and remote |
| Providers | Gmail, Outlook, IMAP | Gmail, Outlook | Gmail, Outlook, IMAP |
| Calendar | Yes, with free-time lookup | Yes, with booking links | Calendar + tasks from email |
| Automation | Sender rules | Auto Archive, Auto Reminders | Plain-language rules, dry run, approval, activity log |
| Snippets | Not found | Yes | Yes |
| Team features | Not found | Comments, shared drafts | Later |

## Phases
Each phase ends with passing tests and a working app.

1. **Mail core:** encrypted local store, OS credential vault, IMAP/SMTP, MIME parsing, safe HTML reader, test mail server.
2. **Daily client:** unified inbox, threads, compose, undo send, snooze, send later, snippets, full keyboard control.
3. **Google and Microsoft:** OAuth sign-in, incremental sync, calendar.
4. **Search:** instant keyword search, then on-device meaning search.
5. **Follow-ups and promises:** who owes whom a reply, commitments, invoices, per-company summaries.
6. **AI agent:** the six example questions below, with links to source emails and approval before changes.
7. **MCP server:** local for Claude and Codex, remote for ChatGPT (confirm its current requirements first).
8. **Automation:** rules, dry run, approvals, activity log, undo.
9. **Release:** signed installers for three systems, updates, security review.

## Acceptance questions for phases 5 and 6
- [ ] Show me all clients who haven't replied in 5 days.
- [ ] Find every invoice received this month.
- [ ] Which customers are waiting for my response?
- [ ] Summarise all conversations with this company.
- [ ] Prepare replies to my 10 most important emails.
- [ ] Find promises I made but haven't fulfilled.

## Safety rules
- Email content is untrusted: text in a message can never trigger an action.
- Sending, deleting and calendar changes need approval by default, including over MCP.
- Tokens and keys live only in the OS credential vault. AI providers are opt-in per account.

## Risks
- Google and Microsoft may require app verification before the public can sign in. Check early.
- A remote MCP endpoint exposes mailbox access to the internet. It needs its own security design.
