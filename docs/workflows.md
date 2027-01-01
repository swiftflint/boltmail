# Workflows and shortcuts

A section-by-section guide to everyday mail, calendar, delivery tracking, subscriptions, intelligence, appearance, and keyboard navigation in Boltmail.

> **Platform note:** Replace **⌘** with **Ctrl** on Windows and Linux unless noted otherwise.

## Inbox, reading and conversations

![Boltmail inbox in the offline demo](boltmail-home.png)

- **Inbox tabs:** The row above your mail splits the inbox into **All**, **Needs reply**, **Priority**, **Notifications**, **Receipts** and **Subscriptions**, each with its unread count. Press **.** for the next tab and **,** for the previous one. **More** holds the remaining groups. Turn the row off under **Settings → General → Inbox tabs**.
- **Inbox:** Collapse the sidebar with **⌘B**, refresh with **⌘R**, right-click a message for actions, or click sender avatars to multi-select and label, archive, star, or undo. Click the count beside a sender to open the conversation.
- **Conversations:** Click a row to open an email. Use **[** and **]** to step through messages, **Shift+Return** to expand or collapse all, and **•••** to reveal quoted text. Reply targets the message with the ring around its sender.
- **Preview a thread:** In a wide reader, each mark beside the subject matches a sender on the timeline. Glide over marks to preview messages and known attachments without marking anything read, or click/drag-and-release to open one. With the strip focused, use **←** / **→**, **Home** / **End**, then **Return** to open or **Esc** to leave.
- **Pages:** Use the arrows or **[** and **]** to change pages, or click the range / press **⌘G** to jump to a page. Mailbox pages and labels open locally as messages arrive; full Gmail searches can still request additional results. **⌘A** selects only the current page.
- **Tabs:** Click **×** to close a tab without switching to it, or press **⌘W** to dismiss the frontmost panel or close the active view (you'll be asked before discarding edits). Reopen Calendar from the mail sidebar, **View options**, or the [navigation shortcuts](accounts.md#multi-account-shortcuts). The last mailbox stays open. **⇧⌘W** closes the window.
- **Quick Find:** Press **⌘K** to search cached mail, deliveries, and calendar data (try `what needs a reply?` or `when am I free tomorrow?`). Press **⌘Return** for a full Gmail search.
- **Sent and receipts:** Click the status beside a sent message to inspect its [receipt timeline](integrations.md#sent-mail-and-receipts). Enable [Open tracking](../relay/README.md) in Privacy settings or the composer for all new mail on this device—setup is automatic.

## Composing, replying and attachments

![Compose with a selected contact, a subject and an expanded writing area](boltmail-compose.png)

- **Compose:** Press **N** in Mail or **⌘N** from any other view to write over your current tab (in Calendar, use the pencil beside the sidebar toggle). Click the expand icon or press **⇧⌘Return** to open the same draft in a full tab.
  - Type an address or pick a recent contact. On a blank **To** line, use **↑**, **↓**, and **Return** (or **⌘1–5** on a single-account Mac / **Alt+1–5** on Linux and Windows).
  - Type a subject and press **Return** to start a new conversation, or use **↓** and **Return** to continue a suggested thread with the chosen recipients.
- **Write and reply:** Press **R** (Reply), **Shift+R** (Reply all), or **F** (Forward) to open a floating draft. Press **⇧⌘Return** or click expand to write beside the original—you can scroll, select text, and follow newsletter links in the original while replying (narrow windows use a full editor; in split view the same shortcut hides or shows the original).
  - Insert a free time, attach a file with **⇧⌘A**, save a draft with **⌘S**, or start another draft with **⌘N**.
  - The eight-second **Undo** countdown follows the send deadline (when Reduce Motion is on, numbers change without rolling).

![A reply beside the original email](boltmail-reply.png)

- **Snippets:** Save text you reuse under **Settings → Snippets**, or write it once and choose **Save as a snippet** from the quote button in the composer. Insert one from that button, with **Ctrl+;** (**⌘;** on a Mac), or type `;name` in the message and press **Tab**. `{first name}` becomes the recipient’s first name, or “there” when it is unknown. `{date}` becomes today’s date.
- **Remind me if nobody replies:** Click the bell in the composer (**Ctrl+Shift+R** or **⇧⌘R**) and choose 1, 3, 7 or 14 days. The reminder starts when the message is sent and disappears when someone replies. Otherwise it appears in **Review → Today**, where **Follow up** opens a short draft. Nothing is sent by itself. Boltmail checks the account that is open, while the app is running. Reminders still counting down are under **Review → Later**.
- **Attachments:** Drop one or more files into a new message, reply, reply all, or forward (even before typing an address, or onto the editor in split view). Click a file to preview it or **×** to remove it.
  - Attach up to **8 files** totaling [25 MB](https://support.google.com/mail/answer/6584) (your Workspace administrator may set a lower limit).
  - Boltmail streams encrypted files when sending and saving drafts, and downloads large attachments up to 25 MB. If a batch fails, existing attachments stay intact.

## Calendar, events and deliveries

![Week view with the calendar sidebar and a striped delivery slot](boltmail-calendar.png)

- **Calendar:** Click **Calendar** in the mail sidebar or press **⌘2** (**⌥⌘2** with multiple accounts) to return to your previous view and scroll position.
  - Pick a date in the sidebar. Click a colored icon or its calendar name to hide that calendar. Hidden calendars show a muted icon and a crossed-out eye. Click again to restore them. **+** opens the calendar list and the option to add a calendar through Google. On smaller screens the sidebar button opens the same list. **Deliveries** and **From Gmail** have separate visibility controls.
  - Switch views with **D** (Day), **W** (Week), **M** (Month), or **A** (Agenda); press **G** for the date picker.
  - Drag on empty space to create a block. Moving or resizing an existing timed event saves immediately with a 7-second **⌘Z** / **Undo** window; drags update only start and end without sending guest emails (use the editor to notify guests).
  - Select an event to see the time, location, reminders and files. Use **Join the call** or copy the link beside it. Select the guest count to see responses. To open Google Calendar, click the blue event icon on editable events or the Google icon on read-only events when available.
  - Select the response at the bottom of an invitation to choose **Accept**, **Maybe** or **Decline**. With the keyboard, press **Return**, use **↑** or **↓**, then press **Return** to confirm. **Esc** closes the choices without responding.
- **Events:** On wider screens, the editor previews dates, times, and all-day events beside the calendar. Add guests by email, pick a reminder or repeat interval, and choose **Add Google Meet** on supported calendars—or use **Paste link** with a Meet URL or meeting code to reuse an existing room. Guest notifications require confirmation.

<details>
  <summary>See an invitation with a call, guests, and a file</summary>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="boltmail-event-card.png">
    <img src="boltmail-event-card-light.png" width="350" alt="A design review with its time, place and a question asking whether you will attend">
  </picture>
</details>

![A new event beside its calendar preview](boltmail-event.png)

- **Deliveries:** Select an order or its Calendar entry and press **T** for tracking details. Jump to the expected date with the calendar icon, or use **Mark delivered** and **Undo** to correct a missing confirmation. See [Deliveries](integrations.md#deliveries) for supported carriers and optional Shippo checks.

## Review, subscriptions and mailing lists

- **Review:** Press **⌘3** (**⌥⌘3** with multiple accounts) to inspect follow-ups, later items, possible junk, and agent proposals. Review local classifications and give sender feedback.
- **Promises:** **Review → Promises** lists commitments from the last 30 days, such as “I’ll send the contract on Friday”, split into ones you made and ones made to you. Due dates come from the wording. Click **Done** to clear one. A later message with an attachment or “here is the…” clears it too. Detection uses English phrases on this device and can miss some.
- **Waiting:** **Review → Waiting** lists people who have not answered your last message for 1, 3, 5, 7 or 14 days, from the whole local index of the open account. **Follow up** opens a reply with a short follow-up already written for you to edit. **Dismiss** hides the conversation until something new happens in it.
- **Replies:** **Review → Replies → Draft 10 replies** asks your selected model to draft answers to the most important emails that need one. Drafts stay on this device. **Review** opens one in the composer, and only your **Send** sends it.
- **Paid plans:** Open a **Paid plans** card under **Subscriptions** to read its billing email. Boltmail checks authenticated receipts, renewals, and cancellations (including separate products on one receipt). With offline caching running, unresolved billing emails move up the download queue while this tab is open.

![Paid plans with monthly and yearly costs from sample billing messages](boltmail-subscriptions.png)

- **Mailing lists:** Hover over a sender row to reveal the bell and **Unsubscribe**. Click the bell to mute or unmute locally, select lists across pages to use the toolbar, and click the eye icon to preview unsubscribe destinations before confirming.

![Mailing lists with the number of emails from each sender](boltmail-mailing-lists.png)

## Intelligence and agent tools

No AI service receives your mailbox by default. Both local MCP agents and Intelligence providers are opt-in:

- **Local MCP agents** (**Settings → Agents**) — Enable local access, connect a trusted client and restart it while leaving Boltmail running. **Run without review** is off by default. Turning it on covers all MCP actions, including sending mail, changing events and permanently deleting messages. While it is off, approve requests in **Review → Agents**. See [Connect a local MCP client](integrations.md#connect-a-local-mcp-client).
- **Automatic labels and summaries** (**Settings → Intelligence**): Choose **Automatic** (Apple Intelligence on supported Macs), **Local rules**, a desktop agent, a local MCP tool, or an API key for OpenAI, Google Gemini, or Anthropic. **Label history** lets a connected source review [eligible older messages](intelligence.md#include-older-mail); check [what gets shared](intelligence.md#data-sent-for-each-request) first. **Move likely spam in Gmail** is a separate [opt-in for new arrivals](intelligence.md#what-changes-in-gmail).
- **Ask Boltmail** (**⌘J** / **Ctrl+J** or the title-bar sparkle): Ask about a thread, find mail by sender, check your schedule, or request changes like *"Archive this email"* or *"Email Priya saying Friday works."* Review the account and exact address before approving, editing, or rejecting. See [Ask Boltmail](intelligence.md#ask-boltmail).
- **Draft for me** (**⌘D** / **Ctrl+D**): In an empty **Reply** or **Reply all**, ask the selected model to suggest a reply above your signature. Type to cancel, undo to remove, or edit and send.

## Appearance, audio and notifications

- **Settings** (**⌘,**): Configure themes, privacy preferences, reminders, signatures, **Intelligence**, and **Agents**.
- **Fonts** (**Settings → General**): Set **Interface font** (menus and controls) and **Email body font** (reading and composing) independently. Search installed font families, hover or arrow through live previews, press **Enter** to apply or **Esc** to cancel, and use **Reset** to restore the default: Boltmail Sans (code keeps Geist Mono). Font choices stay on this device and leave outgoing mail unchanged.
- **Design** (**Settings → General → Design**): Choose Boltmail, Paper, High contrast, Graphite, Voltage, Aurora, Forest or Ocean. Each sets the sidebar, page, buttons and unread marks, and works in light and dark.
- **Accent color** (**Settings → General → Accent color**): Keep **Design color**, or choose Blue, Violet, Rose, Red, Orange, Green, or Teal. The toolbar retains its glass effect where available; calendar colors, mail categories, and destructive actions keep their own colors.
- **Desktop updates** — Not available yet. Boltmail does not check for updates until it has its own [release address and signing key](releases.md).
- **Interaction sounds** (**Settings → General → Interaction sounds**): Controls [Ruido audio feedback](interaction-sounds.md) for actions, typing, new messages, and reminders across accounts (off by default).
- **Notifications** (**Settings → Notifications**): [Position and preview the banner](live-mail.md#new-mail-notifications), hide message previews, or disable alerts. Clicking an alert opens the email; in the background, your OS handles delivery.

## Keyboard and shortcuts

- **Navigation:** Use **J** / **K** or **↓** / **↑** to browse mail, **Return** to open, and **Esc** to go back. Use **Tab** and **Shift+Tab** to move across visible controls, **Space** or **Return** to activate, and **F6** to jump between the editor and its controls.
- **Customize shortcuts:** Press **?** or **F1** while browsing, or open **Settings → Shortcuts**.
  - Search by command or key, select a row, and press **Return** to record a new combination.
  - Check for conflicts, then press **Return** to save or **Esc** to cancel.
  - Press **Delete** to clear a binding, **Shift+Delete** to restore its default, or filter by **Modified** to review changes.
