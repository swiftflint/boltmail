# Performance requirements

These are targets for the installed desktop app. A passing package check covers disk size only. Record measured CPU and memory separately with the build, platform, mailbox size and display scale.

| Resource | Required behavior |
| --- | --- |
| Idle CPU | 0% after activity settles. A quiet window should sleep until input, a scheduled task or an actual data change. |
| Idle memory | Zero sustained growth during idle. Record the full resident size as well as the change from the settled baseline. |
| Normal memory | Aim for 3–4 MB of resident memory during ordinary use. |
| Peak memory | At most 8 MB, including startup, scroll, composing, account switches, indexing, images and animation. |
| Active CPU | Aim for 2–3% of one logical CPU core or less. Check the peak over rolling one-second windows alongside the average. |
| Installed bundle | At most 10 MB, including the executable, fonts, icons, helpers, licenses, and bundled libraries. |

Use decimal MB (1,000,000 bytes). The bundle covers the complete installed app. Encrypted mailbox data and other user files live separately and count toward profile storage. Count all threads of the app for CPU measurements. A running process has a nonzero resident set. Check the idle target as zero sustained memory growth and publish the actual resident size. Do not equate heap usage or proportional memory with total resident memory. Report work in separate processes, including the display server, platform services and optional AI providers, separately where observed.

## Background work

After the first inbox page, Boltmail spaces out batches of older headers, contact pages and local index work. It samples process CPU time between batches and aims for 22 milliseconds of work per second. Network waits count toward that interval. Pending input and explicit user requests take priority. A single batch, a system call or an attachment transfer can exceed the target. Timing measurements include those spikes.

The welcome animation settles after the last drop. A network response does not restart the animation. The outside rim follows the current session. Newly visible controls have their own impact and spread, even when the window has been open for hours. The renderer tracks at most 64 visible surfaces and starts at most two drops at once. The first eight seconds of a large header import take priority over new background decoration. Drops on menus and notifications can still land during that window. It sleeps between spills. Minimized or inactive windows pause the drops and resume them on return. Reduce Motion shows still window artwork and keeps new surfaces clean.

## Release checks

All packagers check the final staged app before replacing the previous build. On macOS this happens after signing the app, its optional helper and bundled libraries. Linux checks the whole directory and Windows checks the single executable with its embedded icon. To check a package directly, compile `clang++ -std=c++17 tools/build-support.cpp -o build/package-support` and run `build/package-support --check-size PATH`.

Run the following on Linux with the packaged release. Each command prints its measurements and returns a nonzero status if any limit is exceeded. Run one replay at a time at both 1× and 2× scale. Repeat ordinary use with the default settings.

```sh
export BOLTMAIL_BIN="$PWD/dist/Boltmail/boltmail"
node tools/measure.mjs --welcome --scale 2 --seconds 6 --hz 60 --check-budget
node tools/measure.mjs --full-inbox --scale 2 --seconds 6 --hz 60 --check-budget
node tools/measure.mjs --full-inbox --plain --scale 2 --seconds 6 --hz 60 --check-budget
```

The sync replay also accepts `--check-budget`. It samples all threads of the client every 20 ms while the test uses the mail and contact indexes, searches for a recipient, downloads an attachment and saves a draft. It records the keyring helper separately.

Include the [mail sync and attachment replay](testing.md#reproduce-the-checks) and the [mailbox import benchmark](testing.md) when changing cache or network behavior. Use a disposable account for any live validation. An offline demo cannot establish the peak of a real mailbox. On Mac and Windows, measure the signed app or release executable with the platform profiler. State the metric used so the different operating systems’ memory accounting stays clear.
