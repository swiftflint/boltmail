import assert from "node:assert/strict"
import { mkdtemp, readFile, readdir, rm } from "node:fs/promises"
import { tmpdir } from "node:os"
import { join } from "node:path"
import { test } from "node:test"
import { build, problems } from "../build.mjs"

const full = { domain: "https://mail.example", owner: "A & B", contact: "help@mail.example", effective: "2027-02-01", repo: "example/boltmail" }
const empty = { domain: "", owner: "", contact: "", effective: "", repo: "" }

async function built(config, check) {
  const dir = join(await mkdtemp(join(tmpdir(), "boltmail-site-")), "dist/")
  try {
    await build(config, dir)
    const files = (await readdir(dir, { recursive: true, withFileTypes: true })).filter(f => f.isFile())
      .map(f => join(f.parentPath, f.name).slice(dir.length).replaceAll("\\", "/"))
    await check(name => readFile(join(dir, name), "utf8"), files)
  } finally { await rm(join(dir, ".."), { recursive: true, force: true }) }
}

test("publishing needs a domain, owner, contact address and date", () => {
  assert.deepEqual(problems(full), [])
  assert.deepEqual(problems(empty), ["domain", "owner", "contact", "effective"])
  assert.deepEqual(problems({ ...full, domain: "http://mail.example/", repo: "nope" }), ["domain", "repo"])
})

test("every link and picture exists, and the finished site has no placeholders", () => built(full, async (read, files) => {
  for (const name of files.filter(f => f.endsWith(".html"))) {
    const html = await read(name)
    assert.doesNotMatch(html, /\{\{|not set\]|noindex.*canonical/)
    for (const [, ref] of html.matchAll(/(?:src|href)="(\/[^"]*)"/g)) {
      const file = ref === "/" ? "index.html" : ref.slice(1)
      assert(files.includes(file) || files.includes(file + ".html"), name + " " + ref)
    }
  }
  for (const [, ref] of (await read("site.css")).matchAll(/url\("\/([^"]+)"\)/g)) assert(files.includes(ref), ref)
  assert.match(await read("privacy.html"), /A &amp; B at <a href="mailto:help@mail\.example">/)
  assert.match(await read("platform.mjs"), /const repo = "example\/boltmail"/)
  assert.match(await read("_headers"), /api\.github\.com\/repos\/example\/boltmail\//)
  assert.equal(JSON.parse(await read("fastmail-client.json")).client_id, "https://mail.example/fastmail-client.json")
}))

test("an unfinished site stays out of search and offers no download", () => built(empty, async (read, files) => {
  assert(!files.includes("sitemap.xml") && !files.includes("fastmail-client.json"))
  const home = await read("index.html")
  assert.match(home, /noindex/)
  assert.match(home, /Not released yet/)
  assert.doesNotMatch(home, /github\.com|<script/)
}))

test("the setup page lists the same permissions as the guide", () => built(full, async read => {
  const docs = await readFile(new URL("../../docs/google-setup.md", import.meta.url), "utf8")
  const scopes = docs.replaceAll("\r", "").match(/```text\n([\s\S]+?)\n```/)[1]
  assert((await read("setup.html")).replaceAll("\r", "").includes(scopes))
}))
