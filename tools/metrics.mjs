import { readFileSync } from "node:fs"
import { basename } from "node:path"

export function footprint(pid, details = false) {
  const values = {}
  for (const name of ["status","smaps_rollup"]) {
    const file = readFileSync("/proc/" + pid + "/" + name, "utf8")
    for (const [,label,kb] of file.matchAll(/^(Rss|Pss|VmHWM|VmRSS|Anonymous|Private_Dirty|Private_Clean):\s+(\d+) kB/gm))
      values[label] = Number(kb)*1024
  }
  if (!values.Rss) throw new Error("Missing resident memory counters")
  if (details) {
    const mapped = new Map()
    let region
    for (const line of readFileSync("/proc/" + pid + "/smaps","utf8").split("\n")) {
      if (/^[\da-f]+-[\da-f]+ /.test(line)) region = basename(line.trim().split(/\s+/).slice(5).join(" ")) || "[anonymous]"
      if (line.startsWith("Rss:")) mapped.set(region,(mapped.get(region) ?? 0) + Number(line.split(/\s+/)[1])*1024)
    }
    values.resident = Object.fromEntries([...mapped].filter(([,n])=>n).sort((a,b)=>b[1]-a[1]))
  }
  return values
}

export function limits(report) {
  const issues = []
  if (report.activity?.peak_1s_percent > 3) issues.push("Sync CPU exceeded 3%")
  for (const [phase, row] of Object.entries(report.phases)) {
    if (row.rss_bytes > 4_000_000) issues.push(phase+" exceeded 4 MB RSS")
    if (row.high_water_bytes > 8_000_000) issues.push(phase+" peaked above 8 MB RSS")
    if (row.peak_1s_percent > 3) issues.push(phase+" CPU exceeded 3%")
    if (phase.endsWith("_idle")) {
      if (row.one_core_percent >= .05) issues.push(phase+" CPU did not settle to 0.0%")
      if (row.rss_delta_bytes > 0) issues.push(phase+" RSS grew")
    }
  }
  return issues
}

export const rounded = n => Number(n.toFixed(3))
const percent = (a,b) => 100*(b[1]-a[1])/(b[0]-a[0])
export function activity(samples) {
  let peak=0, start=0
  for (let i=1;i<samples.length;++i) {
    while (samples[i][0]-samples[start+1][0] >= 1e9) ++start
    if (samples[i][0]-samples[start][0] >= 1e9) peak=Math.max(peak, percent(samples[start], samples[i]))
  }
  const first=samples[0], last=samples.at(-1)
  return { seconds:rounded((last[0]-first[0])/1e9), one_core_percent:rounded(percent(first,last)), peak_1s_percent:rounded(peak) }
}
