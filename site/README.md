# Boltmail website

A small static site: home page, setup guides, privacy policy and terms. It is not published yet. Building needs only Node 22.2 or newer.

1. Fill in [config.mjs](config.mjs): your domain, the person or company behind Boltmail, a support address, the date the policies start and, if downloads are on GitHub, the repository.
2. Have the [privacy policy](content/privacy.html) and [terms](content/terms.html) checked for your country and business.
3. Set `SITE` in `src/onboarding.blood` to the same domain, so the app links to these pages.

```sh
node build.mjs            # preview in dist/, hidden from search engines
node --test tests/*.test.mjs
node build.mjs --release  # stops if anything in config.mjs is missing
```

Upload `dist/` to any static host. [wrangler.toml](wrangler.toml) is ready for Cloudflare once you add your domain.

## Fastmail sign-in

A release build writes `fastmail-client.json`. Fastmail reads it from your domain, so publish the site before turning on Fastmail browser sign-in in the app. It must return JSON directly, without a redirect. No sign-in code or token passes through the website.

## Pictures and fonts

The screenshot shows the app's sample account. Boltmail Sans and Geist Mono ship with their licenses.
