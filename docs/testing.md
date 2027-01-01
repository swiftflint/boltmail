# Testing this build

## Mixed mail providers

Run `blood test` and `node --test --test-timeout=180000 tests/mixed-accounts.test.mjs` on Linux. The latter builds the real UI with a disposable vault, simulated Google and Microsoft responses, temporary TLS certificates and loopback IMAP, SMTP, Graph, CalDAV and CardDAV endpoints. It checks swipes in both directions across three providers, account dots, shortcuts, mailbox-specific read confirmation, cancellation without writes, account isolation, IMAP IDLE, restart and one SMTP submission. No provider credentials are needed. Set `BM_CAPTURE_DIR` to an empty output directory to capture the test UI with ImageMagick.

For a real account acceptance pass, use dedicated test mailboxes. Confirm sign-in, folder discovery, sender identity, MIME attachments, a calendar edit, authentication revocation and reconnection separately for each provider. Check that failing one mailbox does not overwrite another account’s local data.

## Fastmail browser sign-in

After [publishing the client metadata](../site/README.md#fastmail-sign-in), choose Fastmail and enter a test account’s primary email. Leave the app password blank. Confirm the browser prompts for mail access, cancellation leaves existing accounts untouched, and approval returns to the app through `/fastmail` on the local loopback port. Check inbox sync and a send to yourself, then quit and reopen to exercise token refresh. Repeat with the optional app password filled in and confirm no browser is launched.

## Ask Boltmail approvals

Use a sample mailbox or an isolated test account. Ask “Email alex@example.test subject Review saying Friday works.” Check the whole preview, press Return in the empty prompt, then reject it. No message should be queued. Repeat with a long message in a narrow window and scroll with Page Down. Verify the header, prompt and all lines remain readable. Tab focuses Reject first once both actions are visible.

In the sample account approve once, double-click the same spot, then Undo. Expect one recovered draft. Editing from a fresh card should open the full text without sending. Switch accounts, clear chat, wait ten minutes or change an event in Calendar before approval. Verify each stale preview is gone or blocked. On an isolated test provider, verify the reply headers, the label and folder after a change, Calendar guest list and time zone, a rejected server response and an interrupted send. A server error must never show a sent receipt.

## Mac smoke test

With a compatible trackpad and system haptics on, switch accounts, star a message, open Ask AI, attach a file and drag an event across time slots. Check feedback on each change. Cancel the file picker, try sending with an empty To field and scroll a list. Those should be silent. Drag the window edge slowly, then quickly. Expect a light tick after the first few points, spaced ticks through a long drag and no vibration at rest. Turn **General → Haptic feedback** off, repeat, switch accounts and relaunch. Check that the setting is still off.

Run [the Mac setup](getting-started.md#run-on-your-mac) with a dedicated test Google Desktop client. Test both a clean profile and one with a personal client already saved. On first launch, check that only the welcome screen appears. Try **Tab**, **Shift-Tab**, the appearance button and **Privacy & permissions**. From the permissions screen, open **Privacy Policy** and **Terms of Service** with both the keyboard and pointer. Check that they open the public pages without starting sign-in. Disable contact photos before continuing, cancel in the browser, then try again. Confirm Mail opens with the first available page. For a large test account, run the background sync checks below before signing out. After sign-out, relaunch to verify the welcome screen returns.

On the welcome screen, drag each edge and corner continuously, then reverse direction before releasing. The artwork should meet the edges throughout the drag. Repeat with the setup guide and client details open. Check the compact layout, full screen and a move between displays with different scales. In light and dark mode, the Mac appearance button should have a single 32-point surface around its icon. Repeat with Reduce Transparency.

Watch the welcome screen open. The mark and title should settle in under half a second, and the window should then stop requesting frames. With Reduce Motion on, they should appear in place.

Toggle **Include Google Contacts** on the guide, then open the client details. Confirm the switch keeps its position and the track is filled only when enabled. Repeat in light and dark mode. In the signed-in workspace, select Blue. Check for blue switches, buttons and unread marks, then try each design in Settings. The choice should persist through quitting, signing out and switching accounts.

For [personal Google sign-in](google-setup.md#use-your-own-google-client), try a file, drag and drop, JSON paste and manual entry. Check the guide with Contacts off, reject a web client and try a wrong secret. **Save client** must leave the browser closed and store only the setup. Relaunch, sign in, sign out, then relaunch again. Check that the selected client and Contacts preference survive. Verify a locked credential store offers to unlock without launching authorization. Exercise **For this session** and check for a clean relaunch. **Forget client** must leave a retained mail index untouched. Check the other direction by removing the index with a saved client present.

Run `sh tests/mac_signing.sh` to test selection and certificate generation with fake Keychain and signing commands. On macOS, use `./tools/run-macos.sh --setup` once. Record `codesign -dr - dist/Boltmail.app`, quit, rebuild with `./tools/run-macos.sh`, and check the same designated requirement and saved login. Verify that only initial grants prompt. Keep macOS Keychain locked-device protections enabled.

For the sample-specific checks below, run `./tools/run-macos.sh --demo` separately. Quit the demo before connecting a test account.

1. Click the avatar beside the window controls and drag the adjacent empty space to move the window. Check the account picker and the sidebar toggle in both sidebar sizes and in Calendar. Check that the top-right toolbar has rounded corners, crisp icons, and four separate hover targets. Press **⌘R** and check that the refresh icon turns once and stops.
2. Open a draft and use **⇧⌘Return** to expand it. Repeat with a second draft. Type in both. Use the first tab’s **×** and cancel at the prompt. Confirm that the second draft still has its text, selection and undo history. Use **⌘W** to close the current draft. Close Calendar, then use **⌘2** to reopen it. Repeat with a narrow window and the draft overflow menu.
3. Switch between Mail and Calendar and press **⌘B** twice in Mail, changing direction before the sidebar settles. Enable **Reduce motion** in General and try again. With macOS Reduce Motion enabled, General should show that the system controls it. No animation should continue after the controls settle.
4. With the window over a colorful background, toggle light and dark mode and Reduce Transparency. Open the account and message menus. Check text contrast, the selected tab, popover placement and keyboard focus. The native close, minimize and zoom controls should sit in one capsule and align with the sidebar toggle and toolbar icons. Verify the hover glyphs and zoom menu, enter and exit full screen, then move the window across displays. The capsule should follow the buttons without blocking clicks, doubling up or staying behind in full screen. Check **Increase contrast** separately.
5. Press **⌘K**, search for `files from Priya` and open a match. Try reply, start another draft with **⌘N**, switch to Calendar, and return to the draft. Check that the insertion point, text and attachments remain usable.
6. In Calendar, browse a different month using the small arrows, select a date and switch between Day, Week, Month and Agenda in the top-right menu. Toggle each source in the sidebar and check it independently. Click a striped delivery slot for the tracking card.
7. Drag across a free hour. Check the preview while changing the start across midnight, then undo the change. Add participants and, if available, Google Meet. Choose **Cancel** at the notification prompt and verify that the event has not been published.
8. Sign in, quit and relaunch. Check the profile and contact photos. With both public lookups enabled, leave a verified message in Archive while offline. Relaunch online and stay in Inbox. Verify the missing image is cached before opening Archive, the message stays unread, and subsequent launches reuse the thumbnail. Turn off both lookups, restart and verify that neither directory receives requests. Test receiving a direct authenticated meeting request from another account. Check that it appears once without reading the email. Compare the time zone, status and source message. Try a reschedule and cancellation. Check Google’s own event before enabling optional private copies.
9. Send an email to your test account, exercise the undo window and verify that the final message arrives once. Confirm labels, attachments and changes from Gmail on another device. For any failure record the app version, macOS version, action and expected result. Redact email addresses, message bodies, keys and credentials.

## Mail, Calendar and agents

- In **Settings → General → Accent color**, choose Blue and open an email. Check **Reply**, **Forward** and **Open in Gmail** against the **Week** picker in Calendar. Look for an opaque blue center, a fine bright top edge and white labels. Switch to Monochrome and change appearance. Test another color in a dialog with **Cancel**. The neutral and destructive buttons should keep their own colors and the same edge treatment. Try Reduce Transparency and confirm the toolbar changes independently.
- Close Calendar, open it again from the mail sidebar and check that the date and view persist. Drag an editable event to an empty slot. It should stay there without an editor. Press **⌘Z** within seven seconds and check the restored time in Google Calendar.
- Try **Paste link** with a Google Meet code and a complete URL. Verify **Join the call** in the event and **Join Meet** in the message open the correct room. Check that a verified invitation with a time and a Meet link appears once when both Gmail and Calendar supply it. An undated link should require choosing a time.
- In **Settings → Shortcuts**, search for Reply. Record a conflicting combination and cancel. Hold modifiers to check the live keycaps. Save a free combination, relaunch and try it in the reader. Check that typing the old shortcut in a draft only inserts text. Use **Modified** to find the binding and **Shift Delete** to restore it.
- Use **J** and **K** to move through mail, **Return** to open and **Esc** to go back. Tab through visible controls in both directions. Use **F6** to leave an editor, activate a control with **Return**, then return to the text. Verify that only the frontmost dialog accepts input.
- Open an HTML newsletter with a colored header, a table, photos and links. Switch between the original and **More → Simplify layout**. Reply, reply all and forward in turn. Use **⇧⌘Return** to dock the draft, select text from both panes independently, and inspect a newsletter link without opening it. Try a narrow window and verify that the draft, undo history and original layout survive resizing.
- Attach a picture and a text file to a reply. Preview both, use the arrows and press **Esc**. Test a PDF on macOS. Send a test message to yourself, watch the seconds change and undo it. Repeat with Reduce Motion.
- Hover over a toolbar icon, then move to its neighbor. Check that the first tooltip appears after a short pause and the next one follows promptly. Verify that moving away cancels it. Repeat near the window edge and with **Reduce motion** on.
- With a provider selected, open mail with only a classification preview. Check that two lines shimmer immediately under **Highlights** and the provider’s answer replaces them in place. Copy should appear only with a real result. Collapse during loading and check it stays collapsed. Scroll down during loading and verify the same passage stays in view.
- Reopen the email, then restart with offline caching enabled and open it again. The saved summary should appear without a shimmer or another request. Try a slow response, a failed request, a different message, a provider change and reduced motion. Check that the loader stops, stale summaries stay hidden and reduced motion uses static lines.
- Open a review containing a long code block. Copy it while folded, expand it and check indentation, line numbers and diff colors. Check that **Highlights** opens below the subject. Copy the summary, verify its language against the message, then collapse and reopen it. Check that the summary describes the review without quoting the bot’s prompt. When the fallback shows a passage from the message, click it to jump to the source. Try a social share button, the GitHub link and **Unsubscribe**. Inspect the destination and cancel.
- Check **Settings → Intelligence** with Apple Intelligence enabled and disabled. With a test account, choose an optional provider, reveal and hide a key, verify the model menu appears inside the sheet, change models and cancel. A failed test must keep the previous source. A successful test may use paid credits. Verify that only the chosen source receives eligible arrivals.
- Check **Label history** with a disposable mailbox. Pause and relaunch, then resume and inspect an older page. Review the cost and privacy notice before using an external model. Test **Move likely spam in Gmail** with a controlled inbox and verify **Undo** restores the message. Keep the switch off for the rest of the checks.
- Open a meeting near each edge of the window. Check that the card points to the meeting, the title wraps, and the organizer appears once. Copy the call link, expand the guests and notes, then resize the window. The details should scroll while the header and response stay in view. Open the response choices and press **Esc**. Verify that nobody receives an update.
- Open a holiday from a calendar with a long address. Check that the calendar name replaces the group address and that edit, delete and RSVP controls are absent.
- In **Subscriptions**, switch between a paid plan and a mailing list, open the supporting email and go back.
- Turn on **Settings → Privacy → Open tracking** with a disposable test account. Verify **Track opens** is on in the composer and remains on after relaunch. You can [verify the relay separately](../relay/README.md) with synthetic data. Send a message to another test account. Inspect the source for one image and no `Disposition-Notification-To` header. Verify Gmail acceptance appears separately from a subsequent image load and reply. Image caching and preloading can change the observed time.
- In an isolated demo session, connect a client through **Settings → Agents**. With **Run without review** on, try a category change, a draft and a send. Check that the category changes and the draft is saved. Repeat the send with the same request ID and verify only one copy reaches Sent with status `simulated`. Turn the switch off and use a new request ID. Check **Review → Agents**, decline the request and verify its status. Disconnect the client and confirm it loses access. See the [tool reference](integrations.md#find-and-read-mail).

## Multiple accounts

Use separate test accounts with distinct messages, calendars and contact photos. For a build with an existing saved sign-in, keep its original data directory.

1. Open the titlebar avatar and choose **Add account**. Cancel once, then add a second account. Verify the first is still available. Choose the same Google identity again and check that it has only one row.
2. Type a name or address in the picker. Try **↑**, **↓**, **Return**, **Escape**, **⌘⇧M** and **⌘⇧[** / **⌘⇧]**. Press **⌘1** and **⌘2** in the filtered picker and in an empty composer. Verify that mailbox order is stable. Click and drag the account dots and swipe both ways in the sidebar. One gesture should switch once. Vertical scroll and gestures over the message should leave the account unchanged. Check **⌥⌘1–3** and the corresponding View menu items, and verify that Quick Find still filters with **⌘1–6**. Check Mail, Calendar, Settings, the collapsed sidebar and a narrow window. With five or more accounts, check that search stays visible as rows scroll.
3. Start a reply with an attachment, switch accounts and open Search. Verify the reply, recipients, search results and calendars belong only to their respective accounts. Return to the draft, quit and reopen. Check both the selected mailbox and the draft. Repeat with the network disconnected and offline caching enabled.
4. Trigger new mail for an inactive test account. Check the in-app banner, then repeat with the window in the background. Opening each alert should select the right account and message. Switching during Undo Send should leave the countdown on the sending account. Return before it expires and undo the send.
5. Sign out of one account and relaunch. Check that the other account remains available. Reconnect the original and confirm its retained index resumes. Repeat with **Remove data…** and verify only that account gets a fresh index.
6. Disable notifications in the second account. Restart on the first, deliver new test mail to the second, and allow time for a background check. Take the test network offline, switch accounts and verify the second inbox shows the new message. With offline caching on, check the most recent small body too.
7. Delay a mark-as-read, a draft save and a scheduled send. Switch away and back before the responses arrive. Check that each request completes once for the original account. Reject an edit and verify its original mailbox rolls back. Repeat with an expired token.

## Mail pagination

After building on Mac, quit Boltmail and run `open -n dist/Boltmail.app --args --demo --full-inbox` from the repository root. This opens a 512-message sample mailbox offline.

1. Scroll to the bottom. Check that the last row is fully visible and that the range beside the filters stays put. Click the right chevron, press **[** to return, then click the range and jump to the last page. Check the range and the disabled arrow at each end.
2. Select all on one page, turn the page and confirm the selection clears. Switch to Calendar and back. The mailbox should keep its page. Open Drafts and check that the pager disappears.
3. Repeat with a narrow window, Reduce Motion and Reduce Transparency. The current page should stay legible in both themes. Press **⌘G**, enter a valid page and press Return. Test an out-of-range value and Escape.
4. Quit the demo. In a connected mailbox with more than 35 messages, test the next page, a label, unread mail and a Gmail search. Normal mailbox pages should change while offline. A full Gmail search can only advance to a known cursor. Check that editing the query starts over and that returning from a thread keeps your page.

## Background sync

1. Use a saved account with more than 500 messages and **Encrypted offline cache** enabled. Verify that the first inbox page opens before the older folders finish. Check that the progress card sits clear of Review and the account controls.
2. Open a message, switch to Calendar, and start an unsent draft. Let a few batches finish. Verify the reader and draft tabs, selection, text and scroll position. Confirm that page ranges and counts grow as the local index fills.
3. Click the card, close details with **Esc**, then click **−**. Check the toolbar indicator, the sidebar restore control in details, the narrow window layout, both themes, Reduce Motion and Reduce Transparency.
4. Record the count and quit normally. Disable networking and reopen. Check that already downloaded pages and message bodies open, with the previous count intact. Reconnect and verify the import advances. Leave the app running for this check. Explicitly removing saved mail should clear the checkpoint. Signing out should leave a retained encrypted mail index available for the same Google identity.
5. The Blood tests replay a rolling quota window for 28,000 messages, mixed success and throttle responses, expired Google cursors, unavailable credentials and progress controls. The desktop provider tests interrupt both a second listing and an in-flight IMAP range after a legacy login reconnects through **Settings → Privacy → Google access**. They relaunch with separate provider connections and verify that the upgraded refresh token and the uncommitted range are reused, including when the existing keyring entry is read-only. A new account without a usable keyring remains session-only.
6. Sign out partway through an IMAP range and return with the same account. Verify the app resumes at the range boundary. Repeat after a full sync and send a new message while signed out. Only the new message should need a body download. Confirm that another Google subject with the same address sees a separate index and that **Remove saved mail…** clears both while signed out.
7. Use a disposable account with more than 1,000 people. During **Indexing contacts**, open Compose, highlight an address, then let another page arrive. The same address should stay highlighted. Quit during contact indexing, relaunch and verify only missing pages load. Check that the last person on the final page appears in Compose and Ask AI.
8. Test a multi-service receipt, two different services billed through the same provider, a one-time order, an incoming merchant payment and a receipt with a Meet link. Verify each recurring plan appears once with its own price. In the reader, alternate dark and light mode. Neutral backgrounds and text should adapt while colored sections and images keep their appearance.

### Replay a large mailbox

Run `./tools/measure-import.sh` from the repository root on macOS or Linux with the normal Blood build dependencies. It compiles a separate program in a temporary directory, creates a disposable encrypted library and removes it on exit. It leaves the desktop profile and Google credentials untouched. The standard sync replay compares its halfway estimate with the remaining time on the simulated Gmail quota clock.

Run `./tools/measure-import.sh --bulk` for the automatic IMAP path. The synthetic account has 99,000 inbox messages, 600 in Spam and 400 in Trash. It reads a mixed first page, simulates a quit after 25,088 headers, rewinds to the encrypted checkpoint and finishes the scan. Verification walks 200 Gmail API pages of 500 IDs each, rejects any redundant metadata request, reopens the finished index and checks every ID, body pointer and folder flag. Only the newest five bodies are available at this stage. The benchmark reports local elapsed time, the slowest processing slice and the transfer size. The desktop yields between slices of up to 35 headers and commits the range once every block is ready. Run `./tools/measure-import.sh --paced` to include the desktop CPU budget between slices without simulated network delays. The replays report peak process RSS and check processing time against a separate stopwatch. The timed replay compares the remaining time shown after restart with the actual time to completion. It also checks that a forecast is available while verifying the last 100 pages. No connection to Google is made.

To add transfer time, run `./tools/measure-import.sh --wire` with Node.js and the OpenSSL command-line tools installed. The test runs with the CPU budget enabled. It starts a temporary TLS server on loopback and points only the disposable client at it. It adds 250 ms per request and paces IMAP response bytes at 10 Mbit/s. The 200 REST pages use the same request delay with local responses. This measures a controlled workload, including a restart. Gmail processing time, user-specific message sizes, throttling, full bodies and attachments are outside the measurement.

The default replay supplies 27,922 synthetic messages in distinct conversations. It opens Inbox at 35, injects a throttle after 210, reconstructs the app from disk, verifies the retry deadline and resumes at the first missing ID. It simulates a second interruption after writing an updated index segment and before publishing the new checkpoint. It then verifies the prior index, finishes the background body downloads, reopens the finished index and checks the IDs and order on all 798 pages and the last body.

The replay then appends two conversations. It retrieves nine replies in reverse order with one full thread request. That case spends 120 [Gmail quota units](https://developers.google.com/workspace/gmail/api/guides/quotas) compared with 540 for nine full message requests. The second response omits a middle reply. After restarting, the replay fetches just that reply and checks the exact stored body for each of the twelve IDs. The Blood tests also cover deleted rows, unexpected messages in the response, duplicates, oversized threads and turning off the cache while a request is queued.

The local processing times include fixture generation and storage. The separate quota clock advances instantly between eligible requests. Neither measures Google network speed, real message sizes or desktop memory.

An upgrade check used the cache writer from `1fe2cd8` with 1,085 synthetic messages spanning three original index segments. After loading that profile, the current writer updated one row in each segment. Both the previous and current checkpoints restored all IDs, the expected labels and sampled bodies. Only the new checkpoint showed the changed flags. After an upgrade, use the new app to read the cache.

## Verify first-run package setup

A fresh checkout can still use a previously verified HTML package. On a Mac with the toolchain installed, test the packaging script with an empty package cache and then reuse that cache offline. Both builds should verify the dependency and leave the lockfile unchanged.

```sh
(
    set -eu
    scratch=$(mktemp -d "${TMPDIR:-/tmp}/boltmail-test.XXXXXXXX")
    trap 'rm -rf "$scratch"' EXIT
    export BLOOD_PKG_CACHE="$scratch/packages"
    cp package.lock "$scratch/original.lock"
    ./tools/package-macos.sh
    BLOOD_OFFLINE=1 GIT_ALLOW_PROTOCOL='' ./tools/package-macos.sh
    cmp package.lock "$scratch/original.lock"
)
```

## Reproduce the checks

Blood 0.0.30 is pinned. Use Clang 19 or newer with C23 `#embed`. For Linux packaging on Debian, install the compiler and native development tools, X11/XRender/Xext, FreeType, Xft, Fontconfig, HarfBuzz, libsodium, curl headers, mbedTLS, nghttp2 and zlib development packages. Install libsecret tools with a working Secret Service for saved sign-in, Zenity for file selection, libjpeg and libpng for contact pictures, and Xvfb, xdotool, xclip, Node.js 22.2 or newer, Clang++, XTest, unzip and D-Bus tools for the desktop tests. Regenerating icons requires pkg-config, Cairo and librsvg’s `rsvg-convert`.

```sh
blood pkg fetch
blood check
blood lint
blood test
tests/native_checks.sh
node --test relay/worker.test.mjs
node site/build.mjs && node --test site/tests/*.test.mjs
node tools/icons.mjs --check
node tools/compile_sounds.mjs --check
tools/package-linux.sh
export BOLTMAIL_BIN="$PWD/dist/Boltmail/boltmail"
node --test tests/*.test.mjs
node tools/measure.mjs --welcome --scale 2 --seconds 6 --hz 60
node tools/measure.mjs --full-inbox --scale 2 --seconds 6 --hz 60
node tools/measure.mjs --full-inbox --plain --scale 2 --seconds 6 --hz 60
node tools/measure.mjs --latency --full-inbox --scale 2 --samples 80
node tools/measure.mjs --sync --headers 512 --contacts 20000 --attachment-kib 25600 --download-kib 25600 --https compact --details --keyring
```

Pass `--check-budget` to `tools/measure.mjs` for the desktop or sync workload to report each overrun in the JSON output and return a nonzero exit code. The optional Linux profile build also needs compiler-rt and llvm-profdata matching Clang, xauth and timeout. Set `BOLTMAIL_PGO=required` for a reproducible check that fails when the training step is unavailable. Use `BOLTMAIL_PGO=off` to check the standard release separately.

The desktop tests use a private X server and inspect rendered pixels. The latency probe checks each transition’s first changed pixel and the settled result. The Mac display list test runs with Apple Foundation or GNUstep and verifies which controls need redrawing. Checking the native glass material requires a Mac.

The provider suite uses simulated Google responses, a disposable home and local callback. The optional keyring test uses a private D-Bus session and a disposable GNOME keyring. The HTTPS measurement fetches Google’s public Gmail discovery document to load the real TLS stack. Its mailbox, uploads and downloads use synthetic data.

For the app updater, run the [local installer and release checks](releases.md#local-verification). The tests stage synthetic packages away from this checkout and use disposable signing keys.

## Release measurements

### Calendar event card

On 29 December 2026 the Linux profile included opening **Design review** and its RSVP menu in the offline demo. Across three fresh launches per build at 2×, opening both surfaces increased mean process RSS by 0.47 MB with this profile and 1.15 MB with the previous profile. The measurement starts with the calendar visible and the pointer over the event.

In a separate 2× replay of an earlier build, the open card used 0% CPU with no RSS growth over five idle seconds. Repeated open and close actions peaked at 1.70% of one core over a one-second window. Total RSS reached 9.55 MB in the calendar replay and 11.46 MB in the 512-message full-inbox replay, above the [8 MB peak target](performance.md). The full-inbox replay peaked at 2.82% of one core.

### Titlebar and calendar revision

The 29 December 2026 build measured 5,915,952 bytes for the full profile-optimized Linux package and 7,619,584 bytes for the Windows x64 cross-build including the embedded icon. The Linux 2× full-inbox replay used 0% CPU and 9.65 MB RSS in the quiet inbox. Its peak one-second CPU reading was 2.83% and the highest observed RSS was 11.38 MB. Both measured packages fit the 10 MB limit. Resident memory exceeded the [target](performance.md). The Apple Silicon package still needs a native Mac check.

### Desktop updater and drop animation

On 29 December 2026, the app at `38d1aad` measured 5,877,392 bytes for the full Linux x86-64 package and 7,567,872 bytes for the Windows x64 cross-build including its icon. The Windows executable ran under Wine. Both reported `0.1.0`. The native Mac and Windows packaging jobs are reserved for a future tag.

The 2× Linux desktop replay used a 1140 × 708 logical window, a synthetic full inbox and the default effects. The quiet inbox used 0% CPU and stayed at 9.53 MB RSS. Typing reached 11.17 MB resident memory. The highest rolling one-second CPU reading was 3.35% during pointer movement. The two measured packages fit the 10 MB limit. Memory and peak CPU exceeded the [performance targets](performance.md).

### Earlier baseline

These results come from the 29 December 2026 desktop code at `575a96f`. Sizes use decimal MB. The [performance requirements](performance.md) cover the complete package, active CPU and resident memory. Disk size and RAM are independent checks.

| Package | Complete size | Verification |
| --- | ---: | --- |
| Linux x86-64, profile optimized | 5,198,736 bytes | Packaged, launched and tested in Xvfb |
| Linux x86-64, standard | 5,045,296 bytes | Packaged with `BOLTMAIL_PGO=off` and passed the MCP smoke test |
| Windows x64, cross-built test executable | 6,874,624 bytes | Includes the icon. Tested sign-in setup with synthetic data, restart and 48 resize steps in Wine |

The size gate accepts exactly 10,000,000 bytes and rejects one byte more. The Windows SDK package and a signed macOS app still need native checks. Cross-compiling the Apple Silicon application code on Linux does not measure AppKit, the signed helper or the final Mac bundle.

### Desktop replay on Linux

The profile-optimized release used a 1140 × 708 logical window. Each desktop run used 512 synthetic messages, six seconds per input phase and 60 inputs per second. It included hovering, scrolling, opening and closing messages, switching calendar views and typing in a floating composer. CPU counts all app threads relative to one logical core. RSS includes resident shared libraries. The X server runs separately.

| Workload | Scale | Settled RSS | Peak RSS | Highest one-second CPU |
| --- | ---: | ---: | ---: | ---: |
| Welcome and permissions | 1× | 7.96 MB | 8.49 MB | 0.78% |
| Welcome and permissions | 2× | 7.94 MB | 8.53 MB | 0.79% |
| Inbox with animated edges (since removed) | 1× | 8.81 MB | 10.73 MB | 1.66% |
| Inbox with animated edges (since removed) | 2× | 8.83 MB | 10.76 MB | 1.99% |
| Inbox without animated edges | 1× | 9.67 MB | 10.46 MB | 1.69% |
| Inbox without animated edges | 2× | 9.58 MB | 10.42 MB | 2.62% |

The welcome replay includes opening Privacy & permissions. The runs without animated edges include an earlier visit to Settings to change the preference. The inbox and welcome idle phases reported 0.0% CPU and no RSS growth. A separate 60-second run at 2× recorded no CPU time and held steady at 8,716,288 resident bytes.

**The app exceeded the 3–4 MB normal and 8 MB peak RSS targets.** The desktop input replay stayed within the 3% CPU target with animated edges enabled. The sync and transfer tests below exceeded that CPU target.

### Interaction latency

| Action | First change, median | First change, 95th percentile | Target pixel, median |
| --- | ---: | ---: | ---: |
| Next page | 7.22 ms | 11.24 ms | 7.22 ms |
| Open email | 7.79 ms | 13.60 ms | 7.79 ms |
| Compose | 24.38 ms | 28.28 ms | 195.21 ms |
| Switch to Calendar | 8.81 ms | 11.71 ms | 121.23 ms |
| Quick Find | 11.30 ms | 28.72 ms | 11.30 ms |

Each action ran 80 times after three warmups at 2× scale. The test samples a pixel in the native window from key injection through its first change and then its expected value. The probe checks that the target color holds for 35 ms and reports the first frame of that interval. This separates initial feedback from the floating composer's fade. The measurements exclude physical display latency and Google round trips.

### Contacts, attachments and import

The instrumented release used the compact HTTPS and font libraries, a synthetic provider, encrypted storage and an isolated GNOME keyring. It loaded 20,000 saved contacts and 512 headers, selected the last contact by keyboard, and verified a 25 MiB attachment in each direction byte for byte. The client peaked at **17.67 MB RSS and 11.17% CPU** over a one-second window. The separate keyring helper peaked at 12.69 MB. Only the public discovery request used Google's servers.

A standalone replay indexed 100,000 synthetic headers over loopback TLS with a 10 Mbit/s IMAP limit and 250 ms of added latency per request. It resumed after 25,088 messages, checked 200 API pages and finished in **5 minutes 49 seconds**. The forecast on restart was 274 seconds and the remaining work took 273.6 seconds. Only the five newest bodies were downloaded. The fixture generated the REST responses locally.

That process used 5.43 CPU seconds over 349.41 seconds of elapsed time and peaked at **37.31 MB RSS**. A separate process-clock sample observed a one-second CPU spike of 23.28% when the test reopened the finished index and validated every ID, body pointer and folder flag. The unpaced local replay without TLS peaked at 25.97 MB. These measurements include the test harness and system libraries loaded by the process. Real Gmail timings and memory depend on message sizes, system resources and the network.
