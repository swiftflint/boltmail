# Getting started

Boltmail is a desktop mail and calendar client built with [Blood](https://github.com/anomalyco/blood), with native AppKit, Win32, and X11 hosts.

> For Linux and Windows packaging instructions, see [Building and verification](building.md).

## Install on your Mac

On Apple silicon with macOS 15 or later, build Boltmail from source (no download is published yet). Open the disk image or extract the archive, drag **Boltmail** to **Applications**, and launch it there. Follow the [Google](google-setup.md), [Microsoft](outlook.md), or [custom mailbox](custom-mail.md) guide to sign in.

## Run on your Mac

Use a native Terminal on an Apple Silicon Mac with macOS 15 or later, [Homebrew](https://brew.sh), and the Xcode command line tools. If needed, run `xcode-select --install` first and wait for the installer to finish.

```sh
cd path/to/boltmail
./tools/run-macos.sh --setup
```

- **Updating an existing checkout:** Quit the running app, then run `git pull --ff-only` followed by `./tools/run-macos.sh`. Keep your saved account connected when updating—Boltmail can resume an unfinished import from an earlier build.
- **Rebuilding later:** After the first build, open `dist/Boltmail.app` directly or rebuild with `./tools/run-macos.sh`.

### What `--setup` does

1. Installs missing [Blood 0.0.30](https://github.com/anomalyco/blood/releases/tag/v0.0.30) and [libsodium](https://formulae.brew.sh/formula/libsodium).
2. Checks the installed Clang for C23 `#embed` support and uses [Homebrew LLVM](https://formulae.brew.sh/formula/llvm) if needed.
3. Fetches the locked Blood HTML package from GitHub via `blood pkg fetch` (requires internet access on the first build; subsequent builds reuse the verified package cache).
4. Verifies the installer digest, bundles libraries, signs locally, verifies the signature, and checks that the packaged executable can enumerate MCP tools. Nothing is notarized or uploaded.

## First launch

- Choose **Google**, **Microsoft**, or **Other mailbox** and follow the [Google](google-setup.md), [Microsoft](outlook.md), or [custom mailbox](custom-mail.md) guide. No shared OAuth credentials ship with Boltmail.
- **Privacy & permissions** lets you review the Privacy Policy and Terms of Service (not published yet) and adjust Contacts access.
- Your inbox opens while [older mail syncs in the background](sync-and-reading.md).

## Keep the same Mac identity across updates

After upgrading from a previous ad hoc build, quit Boltmail and run `./tools/run-macos.sh --setup` once.

- The packager reuses **Boltmail Local Development** or creates a self-signed code-signing certificate and a non-exportable key in your user Keychain, preauthorizing `/usr/bin/codesign` for that key.
- The bundle identifier and Google credential service both remain `com.boltmail.desktop`. Subsequent `./tools/run-macos.sh` builds verify the same signing identity. Nothing is added to the system trust store.
- macOS may request access once for the signing key and once for the existing Google credential after this change. Check the app and item names before allowing persistent access, and use **Always Allow** only for your own trusted build. Keep the existing credential so you retain your encrypted cache. ([Apple Technical Note TN2206](https://developer.apple.com/library/archive/technotes/tn2206/_index.html) explains how Keychain recognizes an updated app.)

### Custom or ad hoc signing

- Export `BOLTMAIL_SIGN_IDENTITY` with an exact certificate name or fingerprint for each build to use an existing certificate.
- Set `BOLTMAIL_SIGN_IDENTITY=-` for an ad hoc build that skips certificate setup (this mode can prompt for Keychain access again after a rebuild). Without a local identity, a plain build also uses ad hoc signing and prints a warning.

## Offline demo mode

Sample mail and events are available only in the isolated offline demo. Quit the normal app and run:

```sh
./tools/run-macos.sh --demo
```

To return to your real account, quit the demo and open the app normally.

## Platform experience and macOS polish

The horizontal tabs, collapsible sidebar, Boltmail Sans, and Geist Mono are shared across hosts. On macOS, Boltmail integrates deeply with native system features:

- **Vibrancy and Liquid Glass:** The sidebar and tab strip use native vibrancy; window controls, toolbar, and transient menus use Liquid Glass when available. Reading and writing surfaces filter more of the desktop color. System **Reduce Transparency**, **Increase Contrast**, or Boltmail's opaque setting switch off the translucent background.
- The avatar beside the window controls opens the account picker and shows connection status on hover. Use the sidebar toggle beside the tabs to collapse the sidebar. With multiple accounts, swipe horizontally in the sidebar or click a dot at the bottom to switch.

- **Reduce motion:** **Settings → General → Reduce motion** keeps the welcome artwork still and makes tabs, the sidebar, menus, switches, and the composer change instantly. Boltmail also follows macOS's [Reduce Motion setting](https://developer.apple.com/documentation/appkit/nsworkspace/accessibilitydisplayshouldreducemotion).
- **Haptic feedback:** On a compatible Mac trackpad, you'll feel a light tap when switching accounts, starring a message, docking the composer, attaching files, or snapping a calendar event into place—plus spaced ticks when dragging a window edge to resize. Disable via **Settings → General → Haptic feedback** for all accounts on this Mac.

---

**Next:** [Set up your Google OAuth client →](google-setup.md)
