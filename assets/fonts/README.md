# Boltmail typography

The executable embeds these fonts. The Linux package embeds each face as a separate gzip member and restores the original bytes on first use. Each host loads them privately and falls back to local system fonts for unsupported glyphs. The app makes no network requests for fonts. Use `boltmail --font-licenses` to print both notices.

- **Boltmail Sans** is the app's own interface font, in Regular, Medium and SemiBold. It is built from open-licensed outlines by Josh Puckett and the [Inter](https://github.com/rsms/inter) project. Our changes give every dot the diagonal cut of the app mark and icons, give l a tail, and give digits one width. Run `python tools/make_font.py` to rebuild it from [source](source). [License](BoltmailSans-OFL.txt)
- [Geist Mono](https://github.com/vercel/geist-font) by the Geist Project Authors supplies keyboard hints, codes, calendar ticks and tracking references. Regular is the unmodified TrueType face from [v1.10.0](https://github.com/vercel/geist-font/releases/tag/v1.10.0). [License](GeistMono-OFL.txt)

Both fonts use the SIL Open Font License 1.1, which also applies to Boltmail Sans. Keep both notices with any distributed builds.
