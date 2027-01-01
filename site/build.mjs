// Builds the static website into dist/. Needs Node only.
import { cp, mkdir, readFile, rm, writeFile } from "node:fs/promises"
import { fileURLToPath } from "node:url"
import settings from "./config.mjs"

const here = name => fileURLToPath(new URL(name, import.meta.url))
const esc = s => s.replace(/[&<>"]/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c])

export function problems(config) {
  const list = []
  if (!/^https:\/\/[a-z0-9.-]+$/.test(config.domain)) list.push("domain")
  if (!config.owner) list.push("owner")
  if (!/^[^\s@<>"]+@[^\s@<>"]+$/.test(config.contact)) list.push("contact")
  if (!/^\d{4}-\d\d-\d\d$/.test(config.effective)) list.push("effective")
  if (config.repo && !/^[\w.-]+\/[\w.-]+$/.test(config.repo)) list.push("repo")
  return list
}

const pages = [
  ["index", "/", "Boltmail: AI email app with a built-in MCP server", "A fast, private desktop email app with an AI assistant and MCP server. Connect Claude or Codex to Gmail, Outlook and IMAP. You approve every send."],
  ["setup", "/setup", "Google setup · Boltmail", "Connect Gmail, Calendar and optional Contacts to Boltmail."],
  ["outlook", "/outlook", "Connect Outlook · Boltmail", "Connect Outlook or Microsoft 365 mail, contacts and calendars."],
  ["custom-mail", "/custom-mail", "Connect a mail server · Boltmail", "Connect an IMAP and SMTP mailbox, with optional CalDAV and CardDAV."],
  ["privacy", "/privacy", "Privacy Policy · Boltmail", "What Boltmail accesses, where it is kept and how to remove it."],
  ["terms", "/terms", "Terms of Service · Boltmail", "Terms for using the Boltmail app and website."],
  ["404", "", "Page not found · Boltmail", "This page does not exist."],
]

function hero(config) {
  const action = config.repo
    ? `<a class="download" href="https://github.com/${config.repo}/releases/latest"><img src="/icons/download.svg" width="18" height="18" alt=""><span>Download Boltmail</span></a>`
    : `<span class="soon">Not released yet</span>`
  const points = [
    ["Inbox tabs", "Needs reply, priority, receipts and newsletters, each with its own count."],
    ["Never lose a thread", "Get reminded when nobody replies, with a follow-up ready to edit."],
    ["Private by default", "Mail stays encrypted on your computer. AI is optional and off until you choose it."],
    ["Nothing sends by itself", "AI apps ask for your approval before they send, delete or change events."],
  ]
  return `<main class="hero">
  <h1>Email at <em>full speed.</em></h1>
  <p class="lead">A fast, private desktop email app with an AI assistant and a built-in MCP server. Connect Claude or Codex to your Gmail, Outlook and IMAP mail, and approve every send yourself.</p>
  <div class="actions">${action}<a class="guide" href="/setup">Setup guide</a></div>
  <img class="shot" src="/inbox.png" width="1425" height="925" alt="The Boltmail inbox with tabs for mail that needs a reply, priority mail, notifications, receipts and subscriptions.">
  <ul class="points">${points.map(([t, d]) => `<li><h2>${t}</h2><p>${d}</p></li>`).join("")}</ul>
</main>`
}

export function render(config, [name, route, title, description], content) {
  const ready = !problems(config).length
  const body = name === "index" ? hero(config)
    : name === "404" ? `<main class="article"><h1>Page not found</h1><p><a href="/">Back to Boltmail</a></p></main>`
    : `<main class="article">${content
        .replaceAll("{{OWNER}}", esc(config.owner || "[owner not set]"))
        .replaceAll("{{CONTACT}}", config.contact ? `<a href="mailto:${esc(config.contact)}">${esc(config.contact)}</a>` : "[contact not set]")
        .replaceAll("{{EFFECTIVE}}", config.effective ? `<time datetime="${config.effective}">Effective ${config.effective}</time>` : "Draft, not in effect")}</main>`
  const link = (href, text) => `<a href="${href}"${href === route ? ' aria-current="page"' : ""}>${text}</a>`
  const head = ready && route ? `<link rel="canonical" href="${config.domain}${route}">
<meta property="og:title" content="${esc(title)}">
<meta property="og:description" content="${esc(description)}">
<meta property="og:url" content="${config.domain}${route}">
<meta property="og:image" content="${config.domain}/inbox.png">` : `<meta name="robots" content="noindex">`
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${esc(title)}</title>
<meta name="description" content="${esc(description)}">
<meta name="theme-color" content="#0b1638">
${head}
<link rel="icon" href="/icon.svg" type="image/svg+xml">
<link rel="stylesheet" href="/site.css">
${name === "index" && config.repo ? '<script type="module" src="/platform.mjs"></script>\n' : ""}</head>
<body>
<header><a class="brand" href="/"><img src="/icon.svg" width="34" height="34" alt="">Boltmail</a>
<nav aria-label="Site">${link("/setup", "Setup")}${link("/privacy", "Privacy")}${link("/terms", "Terms")}</nav></header>
${body}
</body>
</html>
`
}

export async function build(config, out = here("dist/")) {
  await rm(out, { recursive: true, force: true })
  await mkdir(out, { recursive: true })
  await cp(here("static/"), out, { recursive: true })
  for (const file of ["site.css", "platform.mjs"]) {
    const text = await readFile(here("assets/" + file), "utf8")
    await writeFile(out + file, text.replace('const repo = ""', `const repo = ${JSON.stringify(config.repo)}`))
  }
  for (const page of pages) {
    const own = page[0] !== "index" && page[0] !== "404"
    const content = own ? await readFile(here(`content/${page[0]}.html`), "utf8") : ""
    await writeFile(`${out}${page[0]}.html`, render(config, page, content))
  }
  const api = config.repo ? ` https://api.github.com/repos/${config.repo}/releases/latest` : ""
  await writeFile(out + "_headers", `/*
  Content-Security-Policy: default-src 'none'; script-src 'self'; connect-src 'self'${api}; style-src 'self'; font-src 'self'; img-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'
  Referrer-Policy: no-referrer
  X-Content-Type-Options: nosniff
  Permissions-Policy: geolocation=(), microphone=(), camera=(), payment=()
`)
  if (problems(config).length) return
  await writeFile(out + "fastmail-client.json", JSON.stringify({
    client_id: `${config.domain}/fastmail-client.json`, client_name: "Boltmail", client_uri: `${config.domain}/`,
    logo_uri: `${config.domain}/icon.svg`, policy_uri: `${config.domain}/privacy`, tos_uri: `${config.domain}/terms`,
    redirect_uris: ["http://127.0.0.1/fastmail"], grant_types: ["authorization_code", "refresh_token"],
    response_types: ["code"], scope: "urn:ietf:params:oauth:scope:mail offline_access", token_endpoint_auth_method: "none",
  }, null, 2) + "\n")
  await writeFile(out + "robots.txt", `User-agent: *\nAllow: /\nSitemap: ${config.domain}/sitemap.xml\n`)
  await writeFile(out + "sitemap.xml", `<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n${pages.filter(p => p[1]).map(p => `<url><loc>${config.domain}${p[1]}</loc></url>`).join("\n")}\n</urlset>\n`)
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const missing = problems(settings)
  if (process.argv.includes("--release") && missing.length) {
    console.error("Not ready to publish. Fill in site/config.mjs: " + missing.join(", "))
    process.exit(1)
  }
  await build(settings)
  console.log(missing.length ? "Preview built in site/dist. Still missing: " + missing.join(", ") : "Website built in site/dist")
}
