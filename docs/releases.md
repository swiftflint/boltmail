# Desktop releases and updates

> **Not live yet.** Update checks are off until Boltmail has its own release address and signing key. Set `BM_RELEASE_ROOT` in [release.h](../native/release.h), replace the placeholder `assets/release-public.der` (its private half was never kept, so nothing can be signed with it), then turn on `UPDATES_LIVE` in [updates.blood](../src/updates.blood).

Once live, Boltmail checks its releases once when a desktop session starts. **Settings → General → Check for updates** shows the installed version and starts a manual check. You can also assign **Check for updates** a keyboard shortcut.

- **Later** keeps the current version. You can check again at any time.
- **Download now** streams the package to private local storage. The bar shows bytes received against the signed archive size. You can hide progress and keep working.
- **Restart** verifies the package again, saves draft recovery and swaps the installed app. Active sends, pending writes, unsaved calendar changes and failed draft recovery prevent replacement.
- **Restart later** records the exact approved update for the next desktop launch. That launch can complete the installation offline. Quitting with only a download leaves it ready for a decision.

Checks and progress are shared by all accounts. Neither the sample mailbox nor the MCP server starts an update check. Checks go directly to GitHub without Google credentials, account names, mail, contacts or a repository token. Until the first release, GitHub can return a missing asset. Automatic checks stay quiet in that case. Manual checks report that no public release is available.

## Installations

On Mac, open the DMG, drag **Boltmail** onto **Applications**, eject the disk image, then launch Boltmail from Applications. The Mac ZIP remains available for the automatic updater.

On Windows and Linux, extract the entire ZIP into a location you can write to. Keep the original application name and store personal files outside the installation.

| Platform | Release asset | Installed item |
| --- | --- | --- |
| Apple Silicon, macOS 15+ | `Boltmail-macos-arm64.dmg` | `Boltmail.app` |
| Windows x64 | `Boltmail-windows-x86_64.zip` | `Boltmail.exe` |
| Linux x86-64 | `Boltmail-linux-x86_64.zip` | `Boltmail/boltmail` and the files beside it |

The updater uses the running executable’s location. It refuses to exchange an unpackaged build, a directory with unrecognized files or a read-only installation. The replacement is unpacked beside the installed app. Linux and macOS exchange the two directories atomically on supported filesystems. Windows renames the old executable before moving the new one into place. A failed launch triggers a rollback attempt. The new app cleans up the previous package once its event loop starts.

## Publish from a tag

The [release workflow](../.github/workflows/release.yml) starts only on a pushed version tag. Branch pushes never publish a release. When the dependency lock, compiler installer or native build recipes change on `main`, [a separate workflow](../.github/workflows/release-cache.yml) primes the caches for future tags. This lets tags reuse [the default branch cache](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching) without a signing environment or a write token.

1. Set the same stable `X.Y.Z` in [package.blood](../package.blood), [APP_VERSION](../src/updates.blood) and [CFBundleShortVersionString](../packaging/Info.plist). Update the Mac build number as appropriate.
2. Run `node tools/release.mjs validate --tag vX.Y.Z` with that version. Commit the reviewed sources. Push the matching tag when ready to publish. Both `vX.Y.Z` and `X.Y.Z` are accepted. Use only one spelling per version.
3. The version gate starts native packaging on all three platforms and a separate test job in parallel. Each runner verifies its pinned [Blood compiler](https://github.com/anomalyco/blood/releases/tag/v0.0.30) archive, checks the built executable’s `--version` and tests its package. The complete installed app must fit within 10,000,000 bytes including embedded resources, libraries, helpers and signatures.
4. As soon as the Mac build passes, a fresh Mac runner signs the Mac app and submits it to Apple. It staples the ticket and verifies the updater ZIP. The job packages that same app and a link to Applications in a Finder window using [the installer layout](../packaging/dmg/layout.json). It signs and notarizes the DMG separately, staples the ticket, then mounts the read-only installer to verify both signatures, Gatekeeper assessments, app contents and the Applications shortcut. Any failure blocks publication.
5. After all tests, platform builds and notarization pass, the publishing job checks the tag again, signs all three manifests and verifies the signatures against the app’s public key. It uploads the Mac DMG, three ZIPs, three manifests and `SHA256SUMS.txt` to a draft before publishing. An older maintenance version cannot replace a newer release as the default update. An already published version fails the gate.

All files and encrypted [Actions secrets](https://docs.github.com/en/actions/security-for-github-actions/security-guides/using-secrets-in-github-actions) belong to this repository. Restrict permission to push release tags to trusted maintainers. Publishing uses the workflow’s temporary GitHub token. The packages use no GitHub credentials.

The [shared setup action](../.github/actions/release-setup/action.yml) rechecks the digest and layout of the compiler archive and verifies the locked Blood package sources on every run. Only Linux reuses compiled curl and FreeType, keyed by build recipe, architecture and installed development packages. Cold builds use the same commands as cache hits. Signing keys, app binaries, update manifests, notarization files and local Blood plan keys are excluded from these caches.

## Signing and verification

[Blood’s built-in updater](https://github.com/anomalyco/blood/blob/0eeb8c50ea9f6d7a316deb3a584a2593e9bd4375/compiler/drive_core/toolchain/update.blood) manages compiler installations. Boltmail has its own update channel for the packaged app.

Set these environment secrets in **macos-signing**. Only the macOS signing and notarization job uses that environment. Limit access to trusted release tags.

| Environment secret | Value |
| --- | --- |
| `APPLE_CERTIFICATE_BASE64` | Base64 of a password-protected .p12 export containing one valid **Developer ID Application** certificate and its private key |
| `APPLE_CERTIFICATE_PASSWORD` | Password for the .p12 export |
| `APPLE_API_KEY_BASE64` | Base64 of the original App Store Connect .p8 file |
| `APPLE_API_KEY_ID` | Key ID for the .p8 file |
| `APPLE_API_ISSUER_ID` | Issuer UUID for a team key. Leave unset for an individual key on Xcode 26 or newer. |

Each signing step uses a temporary keychain and removes it on exit. The app and its nested code use hardened runtime and secure timestamps. The DMG has its own timestamped Developer ID signature. Separate steps use [Apple’s notary service](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow) and delete the temporary keys and app submission ZIP on exit. A rejection or timeout stops the job. The submission ID and available rejection details appear in the job log.

Keep `BOLTMAIL_UPDATE_SIGNING_KEY` as a **repository secret**. Only the publish step uses this RSA-3072 private PEM to sign update manifests. The corresponding [public key](../assets/release-public.der) is embedded in the app. The former self-signed Mac secret is unused.

The Mac updater checks the Developer ID Application chain and requires the same Apple Team ID as the installed app, allowing certificate renewal within that team. It also checks nested code, sealed resources, bundle identifier, executable name and version. Install the first notarized release manually if you previously used a local or self-signed build.

Each `.update` file contains a 128-byte zero-padded descriptor followed by a 384-byte RSA PKCS#1 v1.5 signature using SHA-256. It binds the release tag, exact platform, archive length and SHA-256 digest. The app accepts only a newer stable version and downloads its archive from that tag’s [GitHub release assets](https://docs.github.com/en/rest/releases/assets#get-a-release-asset). The installer accepts a fixed list of uncompressed ZIP members and creates each destination by its compiled name. It rejects links, duplicates, extra files, unsupported formats and size mismatches.

Keep the update key and Apple Team ID stable. GitHub does not offer a download of existing secret values. Plan key changes through a release trusted by installed clients before retiring an identity. A replacement key alone cannot update clients pinned to the original.

## Local verification

Linux tests use disposable keys, local file-backed release responses, an isolated profile and a private display. No tag or release is created.

```sh
blood test
bash tests/native_checks.sh
bash tests/release_signing.sh
node --test tests/updates.test.mjs tests/update-window.test.mjs tests/release-https.test.mjs
```

Set `BOLTMAIL_TEST_WINE` to the path of Wine’s 64-bit executable and run `node --test tests/updates.test.mjs` for the optional cross-compiled Windows installer checks. These require Clang 19 or newer, MinGW and Wine.
