# Intelligence

Choose a source in **Settings → Intelligence**. The category appears beside the subject and in the reader. Click it to find similar messages. **Highlights** shows a saved summary from the selected source as soon as you reopen a message. For a new summary, two lines shimmer below the subject while the provider works. You can read the message or collapse the panel while you wait. With reduced motion enabled, the lines stay still. If the provider can’t return a usable summary, the panel closes. With local rules, highlights can include sentences you can click to find in the message. Use the copy button for the full summary or selected sentences.

## Ask Boltmail

Use **⌘J** on Mac or **Ctrl+J** on Linux and Windows. The sparkle beside the title-bar controls opens the same pane. It stays open across Mail and Calendar. Drag the divider to adjust its width or double-click to reset. Narrow windows show the pane over the current view.

OpenAI, Google and Anthropic answers appear as text arrives. Apple Intelligence and local agents return a complete answer. The pane keeps the source links with the answer. You can stop an in-progress request without adding its partial text to later prompts.

Try “Summarize this thread”, “Find from:Jamie subject:prints” or “What meetings do I have tomorrow?” Press **Return** to ask, **Shift+Return** for a new line or **Esc** to stop. Click a source to see the original. The pencil starts over. Up to 16 turns remain in memory until you start a new chat, switch providers, sign out or quit. Closing the pane preserves the conversation.

The pane uses your active Intelligence source. Without a model, you can still search locally. Selecting the model name opens Intelligence settings. A question shares the text you enter, up to two previous exchanges and a selection of up to ten relevant excerpts. These can include dates, senders, subjects, incoming or sent thread excerpts, event titles, locations, times and order details. It searches indexed headers and previews, the open conversation, visible calendar events and verified orders. Results can be incomplete. Private events and recognizable sign-in codes are excluded. Searching does not mark mail read.

## Ask about Calendar

Try “What meetings do I have next Tuesday?” or “When am I free tomorrow?” Calendar searches of up to 31 days include recently synced events outside the current view. A **Cached** result opens its date for a fresh check. Open the date in Calendar before requesting a change to an archived event.

For a single day, “When am I free” checks for open 30-minute slots between 09:00 and 17:00 on the device. It needs a recent, complete sync for that day. Private appointments block time without sharing their details with a model.

## Review a change in chat

Try “Archive this email”, “Reply to this email confirming Friday” or “Schedule a meeting with alex@example.com tomorrow at 11 for 30 minutes”. For new mail, name the person or enter their exact email address. With local rules alone, open a received message for simple actions, or give the exact text with “Email alex@example.com subject Friday saying See you at noon.”

Try “Send an email to Sam telling him I’ll meet him at 10 AM.” Include the name and the message in the same request. Boltmail prepares a subject and an addressed draft for review. If it needs help choosing Sam, your meeting time stays with the request while you pick the right address.

Boltmail looks up names on this device using the current account’s Google Contacts (when enabled), previous recipients and eligible verified personal senders. If several addresses match, choose a row, type “the second one” or enter the full address. A partial match also needs a choice. Use Tab and Return to pick by keyboard. A single clear match appears by name and address in the approval card. Picking a contact never sends mail.

If you leave out the message, you can give it in the next turn. For example, answer “How are you?” to use those words in the email. You can also ask a connected model to write it with an instruction like “Ask him to bring the prints.” “Send it to Sam” can reuse the previous answer or an open new-mail draft. A follow-up stays with that request for up to ten minutes. If the model connection fails, **Try again** keeps the chosen recipient and details within that window. Cancel or press Esc with the prompt empty to drop it. A new task, a new chat or an account switch also ends it.

For exact wording, put the message after “saying” in quotes, as in `Email alex@example.com subject Review saying "Friday works for me."` The card keeps your words and any line breaks. To answer an invitation, start with “Accept”, “Decline” or “RSVP maybe”. If the model proposes a different response, Boltmail asks you to clarify.

One explicit request can produce **one review card**. Read the sending account, recipients, subject, complete text and any signature, or the specific message or calendar change. Scroll to the bottom of long previews. The pencil on an email opens it in the composer for editing. You'll need to send it yourself. Forwarding here includes text only. Use the composer to include files, Cc or Bcc.

- Only the action button on that card approves the change. In an empty prompt, use **Tab** to focus Reject first, then Tab again for the action. Press **Return** or **Space** on a focused button. **Esc** rejects a pending card from the empty prompt. A typed answer never grants permission.
- A new request replaces an unanswered card. Review expires after ten minutes. New chat, an account switch, a provider change or quitting clears the card. Hiding the pane keeps it until expiry. A stale message, recipient, time or event can require a new request.
- Immediate sends use the usual eight-second **Undo** window. Queued and scheduled mail stays in that account's outbox after approval. Closing the pane or starting a new chat does not cancel it. If Gmail fails to confirm a send, check **Sent** before retrying.

Supported requests include sending, replying, forwarding, drafting, scheduling a send, changing a message's read, star, importance or Inbox state, moving it to Spam or Trash, snoozing, applying an existing label or category, creating a timed event on the primary calendar, moving a single nonrecurring event and responding to an invitation. The event card shows guest emails and whether a Meet link is requested. Bulk changes and permanent deletion are unavailable.

The app selects the action from your instruction. To prepare a preview, the selected model can receive that question, local time, up to three short clarification pairs and relevant numbered excerpts. A locally matched recipient is represented by the word `selected`. The app keeps the directory and suggested addresses on the device. Text you type in the original request, including an explicit address, can reach your model. For standalone new mail or events, excerpts are omitted unless you refer to an open message. Search results, model text, email content and external tools cannot click the approval button. External MCP requests still have their own **Review** queue.

A connected MCP inference tool should return `{"answer":"The review is on Friday."}` for questions. For a preview it should follow the supplied schema with nine string fields, using empty strings for unused fields. When the input has `"recipient":"selected"`, return `"to":"selected"` so the app can fill in the reviewed local address. For example, an archive preview is `{"action":"archive","source":"1","to":"","subject":"","body":"","date":"","time":"","minutes":"","value":""}`. A partial response, an unexpected field or a different action is rejected.

## Draft a reply

Open **Reply** or **Reply all**. With an Intelligence model connected, click **Draft for me**, press **⌘D** on Mac or **Ctrl+D** elsewhere. The hint disappears as soon as you type. Stop with **Esc**. Your new text takes priority over an outstanding suggestion. An accepted draft is one undoable edit above your signature. Review it before sending. Recipients, subject, attachments and send time stay under your control.

The request includes the selected message and up to nine other recent, eligible excerpts from the same thread, ordered by date. Earlier messages you sent help match your tone. When none of those are available, Boltmail can infer simple writing habits such as greetings and brevity from sent mail on your device. It shares only the resulting style cues from unrelated mail. It excludes recognized sensitive content and does not send the editor’s recipients or signature. Remote providers may bill for each request. Thread history may be incomplete while you’re syncing.

This shortcut is limited to replies you start yourself. New messages, forwards, restored drafts and agent-created drafts do not trigger it. You can always write normally.

## What gets labeled

Every indexed message gets a local assessment, including older mail. Inbox badges distinguish personal mail, replies, priority items, receipts, notifications, newsletters and possible spam. Gmail’s category alone cannot make something important. CodeRabbit progress, findings and completions are **Notifications**. A teammate asking for your review can get **Needs reply**. Opening an automated review still shows the findings in Highlights.

The model you choose can refine eligible messages. Your explicit category choices and sender rules take precedence, subject to safety checks. Recognized security codes, orders, calendar invitations and service notices have their own rules. Choose **Local rules** to keep analysis on this device without a language model.

### Include older mail

1. Keep the local cache on. **Labels & highlights** shows progress even during a large import. Boltmail restores local categories and updates them in short batches after an upgrade.
2. On supported Macs, **Automatic** checks eligible saved mail on device when Apple Intelligence is ready. For an API provider, local MCP tool or desktop agent, select **Label history** and confirm the mailbox size and data sharing first. A large mailbox can incur substantial charges. OpenAI, Google and Anthropic process up to 48 short previews together. The limit also depends on the encoded size. Apple Intelligence, desktop agents and local MCP tools process individual messages.
3. Use **Pause** or **Resume** to control older mail. An active request can finish. New arrivals and messages you open get priority. Completed decisions survive a normal quit with caching enabled. A connection or provider error pauses history at the current item. Check the source before resuming.

The counter measures entries checked, including those handled locally or skipped. Changing the model source clears its decisions and history permission. Explicit choices survive. Earlier emails are never moved by this scan. An API batch contains temporary slot numbers in place of Gmail IDs. The client checks every returned slot before saving any decisions. A missing, invalid or repeated result pauses the scan at that group. Resuming a request that was interrupted before the result was saved can incur another charge.

## What changes in Gmail

Categories stay on this device. **Likely spam** stays in the inbox with an amber shield. Open it for the evidence and a **Not spam** or **Move to spam** action. **Review → Junk** lists the highest scores first. **Settings → Privacy → Separate likely spam** can hide flagged rows in the inbox without changing Gmail.

The score ranks evidence out of 100. It does not predict a probability. A score of 55 starts a warning. A model flag alone scores 58. A repeated sales pitch can score 77 after at least three similar earlier messages from that address in 60 days and at least two earlier spam or unread trash records. A matching model warning can raise that to 93. Reading, starring or replying counters the repetition signal. Only the most recent 64 matching records are compared. Repetition alone never moves mail.

**Settings → Intelligence → Move high-confidence spam in Gmail** starts off. With it on, only new, unread Inbox mail scoring at least 90 can move to [Gmail Spam](https://support.google.com/mail/answer/1366858?hl=en).

A model’s spam suggestion needs additional evidence such as a prize scam. Strong local evidence can also trigger a move without sharing the message. Boltmail rechecks eligibility immediately before the request and waits for Gmail to confirm the label change. It protects opened messages, starred messages, replies, recognized contacts, saved sender rules, orders and invitations. No filter catches every mistake.

Use **Undo** on the filtering notice when available, or open **Spam**, right-click the message and choose **Not spam**. Check regularly. [Gmail deletes mail in Spam after 30 days](https://support.google.com/mail/answer/7015314?co=GENIE.Platform%3DDesktop&hl=en). The classifier cannot send mail, unsubscribe or edit a meeting.

## Automatic on macOS

The default **Automatic** option checks [Apple’s on-device language model](https://developer.apple.com/documentation/foundationmodels/systemlanguagemodel) on supported Macs. With Apple Intelligence enabled and the model ready, a separate signed helper creates labels and summaries using [guided generation](https://developer.apple.com/documentation/foundationmodels/generating-swift-data-structures-with-guided-generation). It reads one request from a private pipe, returns a category and sentence and exits. On a disabled or unsupported device, during a model download or if generation fails, local rules still work. No cloud provider is selected automatically.

Build the app with a macOS 26 or newer SDK and the Swift compiler to include the helper. Open **Settings → Intelligence** to check availability. If you enable Apple Intelligence after opening the app, revisit this screen after 30 seconds or reopen Boltmail.

## Using an API key

1. Go to **Settings → Intelligence** on macOS, Linux or Windows. With a connected mailbox and secure storage, choose **Connect** beside OpenAI, Google or Anthropic.
2. **Get API key** opens the [OpenAI](https://platform.openai.com/api-keys), [Google AI Studio](https://aistudio.google.com/apikey) or [Claude](https://platform.claude.com/keys/api-keys) console. Paste the key and pick a model from the dropdown. Keys are separate for each provider. Google sign-in for Gmail and Calendar cannot be used for Gemini.
3. The eye reveals the key for up to 15 seconds. The key hides again if you leave the field, switch apps or start the test.
4. Select **Test & connect** for a new key or **Test & use** for a saved one. The first request classifies a fictional email. A failed test leaves your current source and saved key unchanged. Provider usage can cost money, including the test.
5. **Manage** lets you replace a key, change models, reconnect or **Remove key**. Saved keys open masked. Confirm removal to clear the device copy. Removing the active provider returns the app to its default. To revoke the key itself, use your provider dashboard.

The model menus work offline. Boltmail starts with GPT-6 Luna from the [OpenAI catalog](https://developers.openai.com/api/docs/models), Gemini Helium from the [Gemini catalog](https://aistudio.google.com/docs/models) or Claude Haiku 5.5 from the [Claude catalog](https://platform.claude.com/docs/en/about-claude/models/overview). Pick a different model if your account has access. The choices ship with the app and do not depend on a startup request.

OpenAI uses the [Responses API with structured outputs](https://developers.openai.com/api/docs/guides/structured-outputs) and Google uses the [Gemini Interactions API](https://aistudio.google.com/docs/interactions). Both request `store: false`. Anthropic uses the [Messages API with JSON outputs](https://platform.claude.com/docs/en/build-with-claude/structured-outputs). Only the selected provider receives the request. Its terms and data retention rules apply.

## Using an installed agent

In **Settings → Intelligence → Desktop agents**, pick [Claude Code](https://code.claude.com/docs/en/cli-reference), [Codex](https://developers.openai.com/codex/noninteractive/), [Grok Build](https://docs.grok.com/build/cli/headless-scripting) or [Pi](https://github.com/earendil-works/pi/blob/main/packages/coding-agent/docs/cli.md). Install and sign in to that program first. Choose **Test & use**. The first job uses the same fictional email as the API key test. **Stop using** returns to the platform default. An agent can use a cloud model, retain requests or incur charges under its own settings.

Boltmail launches the program directly with a fixed set of arguments, a limited environment and the prompt on standard input. It requests restricted, non-interactive sessions, disables unneeded tools and rejects requests for permissions or file access. Grok uses a new ACP session and cached login. No mailbox key or provider key from Boltmail is passed to the process. Select only installed programs you trust. Desktop software runs with your user permissions. On Windows this requires native executables. If a client version does not support these controls, update it or use another source.

[Prime Agent](https://github.com/PrimeIntellect-ai/prime-agent) can connect to the mailbox tools in **Settings → Agents**. Its [print runtime](https://github.com/PrimeIntellect-ai/prime-agent/blob/main/crates/pa-cli/src/print_runtime.rs) includes a code execution tool. Boltmail keeps that runtime out of unattended mail processing.

## Using a local MCP tool

Choose **Local MCP**, browse to a trusted executable and enter its tool name. The default name is `classify_mail`. The process starts with no arguments. A launcher you manage can supply any required arguments. The tool must accept a single string named `prompt` or `text`. It receives an instruction and the limited message fields described below.

Return one JSON object as `structuredContent` or a single text item. For example, a reply request can produce the following result.

```json
{"category":"reply","summary":"Confirm the print proofs by Friday."}
```

Allowed categories are `priority`, `personal`, `reply`, `receipt`, `notification`, `subscription` and `spam`. A `spam` response is a suggestion subject to the same checks as every other source. This client supports [modern and initialization-based MCP](https://modelcontextprotocol.io/specification/2026-07-28/basic/versioning) over stdio. It discovers tools without sending mail, checks the selected tool's input schema, and invokes that tool once per job. It accepts no server-initiated actions. Unsupported results, failures, or a timeout leave local rules in effect.

## Data sent for each request

Eligible new arrivals supply a display name or sender domain, subject and short preview to the selected source. **Label history** uses the same fields for saved messages. Opening an email, even an old one, can supply up to 2 KiB of plain body text for a summary. Background body downloads alone do not request summaries.

For automatic analysis, Boltmail skips recognized sign-in codes, risky messages, junk, outgoing mail and drafts. It strips email addresses and web links it recognizes and filters quoted replies, code blocks and common review boilerplate. These checks cannot find every sensitive detail. Use local rules for confidential accounts.

A separate worker handles requests. Up to 256 tasks wait in memory. The index records pending eligible arrivals so a burst can be processed after the queue clears. Failed arrival requests fall back to local rules.

With offline caching enabled, completed Highlights are encrypted on this device for the account that opened the message. Boltmail keeps the most recent 512 annotations in memory and looks up older summaries on demand. A saved summary can appear immediately on reopen, even during reconnect. Incoming labels cannot evict it from disk. Changing the provider or model, turning off offline caching, or signing out clears the saved summaries for that account. API keys are encrypted separately and removed at sign-out.

The [local MCP interface](integrations.md#connect-a-local-mcp-client) has separate permissions. Receiving a prompt for classification grants no permission to browse your mailbox.
