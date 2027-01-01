// Detection is
// local. GitHub only receives a request after someone selects a download.
// The build fills this in from config.mjs.
const repo = ""

export function platform({ userAgentData: hints, platform = "", userAgent = "", maxTouchPoints = 0 }) {
  const os = hints?.platform || platform
  const ua = userAgent
  if (hints?.mobile || /android|ipad|ipod|iphone|\bios\b|mobile|cros|chrome os|windows phone|freebsd/i.test(os + " " + ua)) return ""
  // iPadOS desktop mode reports MacIntel even without a Mobile UA.
  if (/mac/i.test(os + " " + ua) && maxTouchPoints > 1) return ""
  if (/\b(i[3-6]86|armv\d+l?|ppc64\w*|riscv64)\b/i.test(os + " " + ua) && !/win64|wow64/i.test(ua)) return ""
  if (/^win/i.test(os) || /windows nt/i.test(ua)) return "windows-x86_64"
  if (/^mac/i.test(os) || /macintosh/i.test(ua)) return "macos-arm64"
  if (/linux/i.test(os + " " + ua) && !/aarch64|arm64/i.test(os + " " + ua)) return "linux-x86_64"
  return ""
}

export async function downloadURL(target, request = fetch, source = repo) {
  const releases = "https://github.com/" + source + "/releases"
  // The Mac ZIP is reserved for installed clients using the signed updater.
  const asset = "Boltmail-" + target + (target === "macos-arm64" ? ".dmg" : ".zip")
  const timer = new AbortController()
  const timeout = setTimeout(() => timer.abort(), 3500)
  try {
    const response = await request("https://api.github.com/repos/" + source + "/releases/latest", {
      credentials: "omit", referrerPolicy: "no-referrer", signal: timer.signal,
    })
    if (!response.ok) return releases
    const release = await response.json()
    if (!release.draft && !release.prerelease && release.assets?.some(a => a.name === asset && a.state === "uploaded"))
      return releases + "/latest/download/" + asset
  } catch {
    // The releases page also works when API requests are blocked or throttled.
  } finally { clearTimeout(timeout) }
  return releases
}

export function supported(target, hints) {
  const { architecture, bitness, wow64 } = hints
  if (bitness === "32" && !wow64) return false
  if (target === "macos-arm64") return !architecture || architecture === "arm"
  if (target === "linux-x86_64") return !architecture || architecture === "x86"
  return target === "windows-x86_64"
}

export const builds = {
  "macos-arm64": { name:"macOS", icon:"apple", requirement:"Apple silicon · macOS 15+ · DMG" },
  "windows-x86_64": { name:"Windows", icon:"windows", requirement:"Windows x64" },
  "linux-x86_64": { name:"Linux", icon:"linux", requirement:"Linux x86-64" },
}

function setup(link) {
  const preferred = platform(navigator)
  const build = builds[preferred]
  if (!build) return
  const label = link.querySelector("span")
  const icon = link.querySelector("img")
  const generic = label.textContent
  const defaultIcon = icon.src
  link.dataset.target = preferred
  icon.src = "/icons/" + build.icon + ".svg"
  label.textContent = "Download for " + build.name
  link.title = build.requirement
  // MacIntel is also reported on Apple silicon. Only rule a build out
  // when the browser supplies unambiguous architecture hints.
  if (navigator.userAgentData?.getHighEntropyValues) {
    navigator.userAgentData.getHighEntropyValues(["architecture", "bitness", "wow64"]).then(h => {
      if (supported(preferred, h)) return
      delete link.dataset.target
      link.removeAttribute("title")
      icon.src = defaultIcon
      label.textContent = generic
    }).catch(() => {})
  }
  link.addEventListener("click", async e => {
    if (!link.dataset.target || e.metaKey || e.ctrlKey || e.shiftKey || e.altKey || e.button !== 0) return
    e.preventDefault()
    if (link.hasAttribute("aria-busy")) return
    link.setAttribute("aria-busy", "true")
    const url = await downloadURL(preferred)
    link.removeAttribute("aria-busy")
    location.assign(link.dataset.target ? url : link.href)
  })
}

if (typeof document !== "undefined") {
  const link = document.querySelector(".download")
  if (link) setup(link)
}
