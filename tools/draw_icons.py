"""Draw Boltmail's own icon set and pack it into native/bitmaps.h.

python tools/draw_icons.py [path to msedge or chrome]

Every shape below is original. Icons are a 1.5 px line around a soft body, and
containers lose their top-right corner to a diagonal "bolt cut". AI is the bolt.
Writes assets/icons/*.svg, then rasterizes them with a local Chromium browser.
Sender marks in native/bitmaps.h are left as they are.
"""
import math, pathlib, re, subprocess, sys, tempfile
from PIL import Image

root = pathlib.Path(__file__).resolve().parent.parent
out = root / "assets" / "icons"
browser = sys.argv[1] if len(sys.argv) > 1 else r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

def B(d): return f'<path d="{d}" fill="INK" fill-opacity=".24" stroke="INK"/>'
def L(d): return f'<path d="{d}" fill="none" stroke="INK"/>'
def S(d): return f'<path d="{d}" fill="INK" stroke="none"/>'
def c(x, y, r): return f"M{x-r} {y}a{r} {r} 0 1 0 {2*r} 0a{r} {r} 0 1 0 {-2*r} 0Z"
def cut(x, y, w, h, r=1.4, k=2.4):
    corner = f"H{x+w-k}L{x+w} {y+k}" if k else f"H{x+w-r}Q{x+w} {y} {x+w} {y+r}"
    return (f"M{x+r} {y}{corner}V{y+h-r}Q{x+w} {y+h} {x+w-r} {y+h}H{x+r}Q{x} {y+h} {x} {y+h-r}V{y+r}Q{x} {y} {x+r} {y}Z")
def dots(*at, r=.95): return S("".join(c(x, y, r) for x, y in at))
def knock(body, line):
    return (f'<mask id="k"><path d="{body}" fill="#fff" stroke="#fff"/><path d="{line}" fill="none" stroke="#000" stroke-width="1.7"/></mask>'
            f'<rect width="16" height="16" fill="INK" stroke="none" mask="url(#k)"/>')
def star():
    p = [(8 + r*math.sin(i*math.pi/5), 8.5 - r*math.cos(i*math.pi/5)) for i in range(10) for r in [6.3 if i % 2 == 0 else 2.9]]
    return "M" + "L".join(f"{x:.2f} {y:.2f}" for x, y in p) + "Z"

ring, slash, box = c(8, 8, 6), "M2.4 2.4l11.2 11.2", cut(2.6, 2.6, 10.8, 10.8, 1.8, 2.6)
cal = B(cut(2.2, 3, 11.6, 10.8, 1.6, 2.6)) + L("M2.2 6.7h11.6M5.2 1.8v2.3M9.8 1.8v2.3")
page = B("M3.4 3.6q0-1.4 1.4-1.4h4.4l3.4 3.4v6.8q0 1.4-1.4 1.4H4.8q-1.4 0-1.4-1.4Z") + L("M9.2 2.2v3.4h3.4")
bell = "M4 11V7a4 4 0 0 1 8 0v4l1.2 1.2H2.8Z"
eye = "M1.6 8Q4.2 3.6 8 3.6T14.4 8Q11.8 12.4 8 12.4T1.6 8Z"
frame = L("M8 2.8H4.2Q2.6 2.8 2.6 4.4v7.4q0 1.6 1.6 1.6h7.4q1.6 0 1.6-1.6V8")

icons = {
 "alert-circle": B(ring)+L("M8 4.8v3.6")+dots((8,11)),
 "align-left": L("M2.5 4h11M2.5 8h7M2.5 12h9"),
 "archive": B(cut(1.9,2.4,12.2,3.7,1,1.6))+L("M3 6.1v6q0 1.4 1.4 1.4h7.2q1.4 0 1.4-1.4v-6M6.4 9.2h3.2"),
 "arrow-down": L("M8 3v10M4 9l4 4 4-4"), "arrow-left": L("M13 8H3M7 4L3 8l4 4"), "arrow-right": L("M3 8h10M9 4l4 4-4 4"),
 "arrows-collapse": L("M13.5 2.5l-4 4M9.5 3.2v3.3h3.3M2.5 13.5l4-4M6.5 12.8V9.5H3.2"),
 "arrows-expand": L("M9.5 6.5l4-4M10 2.5h3.5V6M6.5 9.5l-4 4M6 13.5H2.5V10"),
 "at-sign": L(c(8,8,2.6)+"M10.6 5.4v3.3q0 1.6 1.5 1.6 1.7 0 1.7-2.4a5.8 5.8 0 1 0-2.5 4.9"),
 "bell": B(bell)+L("M6.6 14.2h2.8"), "bell-off": B(bell)+L("M6.6 14.2h2.8"+slash),
 "bookmark": B("M4 3.6Q4 2.2 5.4 2.2H9.8L12 4.4V13.8L8 10.9 4 13.8Z"),
 "briefcase": B(cut(1.9,5,12.2,8.6,1.4,2))+L("M5.8 5V3.6q0-1.1 1.1-1.1h2.2q1.1 0 1.1 1.1V5M2 9.2h12"),
 "cake": B(cut(2.3,7.8,11.4,6,1.3,0))+L("M8 7.6V5.4M2.4 10.4q1.8 1.7 3.7 0 1.9 1.7 3.8 0 1.9 1.7 3.7 0")+S("M8 1.2q1.9 1.9 0 3.2-1.9-1.3 0-3.2Z"),
 "calendar": cal+dots((5.3,10.2),(8,10.2),(10.7,10.2)), "calendar-blank": cal,
 "calendar-check": cal+L("M5.8 10.2l1.6 1.5 2.9-3"), "calendar-day": cal+S(cut(6,8.5,4,3.4,.8,0)),
 "calendar-week": cal+L("M5.3 9v2.5M8 9v2.5M10.7 9v2.5"),
 "calendar-month": cal+dots((5.3,9),(8,9),(10.7,9),(5.3,11.5),(8,11.5),(10.7,11.5),r=.85),
 "calendar-agenda": cal+L("M5 9.2h6M5 11.5h3.4"),
 "check": L("M3 8.6l3.3 3.2L13 4.6"), "check-circle": B(ring)+L("M5.3 8.2l1.9 1.8 3.5-3.8"),
 "checkbox": L(box), "checkbox-checked": knock(box,"M5.2 8.2l2 1.9 3.7-4"), "checkbox-indeterminate": knock(box,"M5.2 8h5.6"),
 "chevron-down": L("M4 6.2l4 4 4-4"), "chevron-left": L("M9.8 4l-4 4 4 4"), "chevron-right": L("M6.2 4l4 4-4 4"),
 "chevrons-right": L("M3.8 4l4 4-4 4M8.6 4l4 4-4 4"), "clock": B(ring)+L("M8 4.6V8l2.4 1.6"),
 "copy": B(cut(5.6,5.6,8.2,8.2,1.4,2))+L("M10.4 5.4V3.6q0-1.4-1.4-1.4H3.6Q2.2 2.2 2.2 3.6V9q0 1.4 1.4 1.4h1.8"),
 "corner-down-left": L("M13 3v4.2Q13 9 11.2 9H3.4M6.6 5.8L3.4 9l3.2 3.2"), "dots-horizontal": dots((3.2,8),(8,8),(12.8,8),r=1.3),
 "download": L("M8 2.2v7.6M4.7 6.8L8 10l3.3-3.2M2.5 11.2v1q0 1.5 1.5 1.5h8q1.5 0 1.5-1.5v-1"),
 "dumbbell": B(cut(3.2,4,2.4,8,.8,0))+B(cut(10.4,4,2.4,8,.8,0))+L("M5.6 8h4.8M1.3 6.6v2.8M14.7 6.6v2.8"),
 "envelope": B(cut(1.8,3.2,12.4,9.8,1.5,2.4))+L("M2.4 5.3L8 9.3l4.9-3.5"),
 "envelope-open": B("M2 6.6L8 2.2l6 4.4v5.7q0 1.4-1.4 1.4H3.4Q2 13.7 2 12.3Z")+L("M2.4 7.6L8 11l5.6-3.4"),
 "eye": B(eye)+dots((8,8),r=1.9), "eye-off": B(eye)+L(slash),
 "file": page, "file-text": page+L("M6 8.8h4M6 11.2h2.6"), "file-image": page+dots((6.4,8.1))+L("M4.2 12.4l2.5-2 1.5 1.2 1.6-1.8 2.2 2"),
 "file-pdf": page+S(cut(5.4,8.3,5.2,3.2,.7,0)), "file-attachment": page+L("M6.6 8.8v1.8a1.4 1.4 0 0 0 2.8 0V8.2"),
 "filter-lines": L("M2.2 4.2h11.6M4.6 8h6.8M6.8 11.8h2.4"),
 "folder": B("M1.9 4.4Q1.9 3 3.3 3h2.9l1.7 1.8h3.9l2.3 2.3v4.5q0 1.4-1.4 1.4H3.3q-1.4 0-1.4-1.4Z"),
 "forward": L("M3 13v-2.4Q3 7 6.6 7H13M9.6 3.4L13.2 7 9.6 10.6"), "reply": L("M13 13v-2.4Q13 7 9.4 7H3M6.4 3.4L2.8 7l3.6 3.6"),
 "reply-all": L("M14.2 13v-2.4Q14.2 7 10.6 7H6M9 3.4L5.4 7 9 10.6M5 3.4L1.4 7 5 10.6"),
 "gear": B("M8 1.7l5.5 3.15v6.3L8 14.3 2.5 11.15v-6.3Z")+L(c(8,8,2.1)),
 "globe": B(ring)+L("M2 8h12M8 2Q5 4.6 5 8t3 6M8 2q3 2.6 3 6t-3 6"),
 "graduation-cap": B("M8 3L14.8 6.3 8 9.6 1.2 6.3Z")+L("M4 7.9v3.3Q8 14 12 11.2V7.9M14.6 6.5v3.7"),
 "grid": B(cut(2.3,2.3,4.6,4.6,1,0))+B(cut(9.1,2.3,4.6,4.6,1,1.8))+B(cut(2.3,9.1,4.6,4.6,1,0))+B(cut(9.1,9.1,4.6,4.6,1,0)),
 "heart": B("M8 13.5Q2 9.7 2 6.1A3.2 3.2 0 0 1 8 4.6 3.2 3.2 0 0 1 14 6.1Q14 9.7 8 13.5Z"),
 "house": B("M2.6 7.2L8 2.4l5.4 4.8v5q0 1.4-1.4 1.4H4q-1.4 0-1.4-1.4Z")+L("M6.4 13.6V10h3.2v3.6"),
 "inbox": B(cut(2,2.6,12,10.8,1.6,2.6))+L("M2 9h3.1l1 1.7h3.8l1-1.7H14"),
 "tray": B("M2 9h3.1l1 1.7h3.8l1-1.7H14v3q0 1.5-1.5 1.5h-9Q2 13.5 2 12Z")+L("M2.2 8.6L4 3.4h6.6l2.1 1.9 1.1 3.3"),
 "keyboard": B(cut(1.5,3.7,13,8.8,1.5,2.2))+dots((4.4,6.8),(7.1,6.8),(9.8,6.8))+L("M5.2 9.9h5.6"),
 "layout-list": B(cut(2,2.5,4.2,4.2,1,1.5))+B(cut(2,9.3,4.2,4.2,1,1.5))+L("M9 3.5h5M9 5.8h3M9 10.3h5M9 12.6h3"),
 "link": L("M6.8 9.2a2.8 2.8 0 0 0 4 0l2-2a2.83 2.83 0 0 0-4-4l-.8.8M9.2 6.8a2.8 2.8 0 0 0-4 0l-2 2a2.83 2.83 0 0 0 4 4l.8-.8"),
 "list": dots((2.9,4),(2.9,8),(2.9,12),r=1)+L("M6 4h7.6M6 8h7.6M6 12h5"),
 "list-check": L("M1.9 4.4l1.2 1.1L5.3 3M1.9 11.4l1.2 1.1 2.2-2.5M8 4.4h6M8 11.4h6"),
 "lock": B(cut(3,7,10,6.8,1.5,1.8))+L("M5.2 7V5a2.8 2.8 0 0 1 5.6 0v2")+dots((8,10.4),r=1.1),
 "log-in": L("M9.5 2.5h2.5q1.5 0 1.5 1.5v8q0 1.5-1.5 1.5H9.5M2.5 8h7M6.6 5l3 3-3 3"),
 "log-out": L("M6.5 2.5H4Q2.5 2.5 2.5 4v8q0 1.5 1.5 1.5h2.5M6.5 8h7M10.6 5l3 3-3 3"),
 "magnifier": B(c(7,7,4.7))+L("M10.5 10.5l3.4 3.4"),
 "map-pin": B("M8 14.3Q3.2 9.8 3.2 6.6a4.8 4.8 0 0 1 9.6 0Q12.8 9.8 8 14.3Z")+dots((8,6.6),r=1.6),
 "message-circle-question": B("M5.3 13L2.2 13.8l1-2.9A5.9 5.9 0 1 1 5.3 13Z")+L("M6.5 6.2a1.6 1.6 0 1 1 2.5 1.4Q8 8.2 8 8.9")+dots((8,11),r=.85),
 "minus": L("M3 8h10"), "monitor": B(cut(1.8,2.4,12.4,8.6,1.5,2.4))+L("M5.2 13.8h5.6M8 11v2.8"),
 "moon": B("M13.6 9.6A5.9 5.9 0 1 1 6.4 2.4a4.7 4.7 0 0 0 7.2 7.2Z"),
 "package": B("M8 1.7l5.7 3v6.6L8 14.3l-5.7-3V4.7Z")+L("M2.5 4.9L8 7.8l5.5-2.9M8 7.8v6.2"),
 "palette": B("M8 2a6 6 0 1 0 0 12q1.6 0 1.6-1.4 0-.7-.5-1.3-.5-1.2.8-1.3h1.7Q14 9.8 14 7.5 13.5 2.3 8 2Z")+dots((4.9,8.2),(6.4,5.2),(9.8,5.1)),
 "panel-left": L(cut(1.9,2.7,12.2,10.6,1.8,2.6))+S(cut(3.7,4.5,2.6,7,.6,0)),
 "sidebar": B(cut(1.9,2.7,12.2,10.6,1.8,2.6))+L("M6.6 2.7v10.6"),
 "paper-plane": B("M14.1 1.9L1.8 6.7l4.8 2.5 2.4 4.9Z")+L("M6.6 9.2l3-3"),
 "paperclip": L("M13 7.3l-5.1 5.1a3 3 0 0 1-4.3-4.3l5.5-5.5a2.05 2.05 0 0 1 2.9 2.9l-5.2 5.2a1 1 0 0 1-1.5-1.4l4.6-4.6"),
 "pencil": B("M2.4 13.6l.8-3.5 7.3-7.3q.8-.8 1.7 0l1 1q.8.9 0 1.7l-7.3 7.3Z")+L("M9.3 4l2.7 2.7"),
 "pencil-square": frame+B("M6.2 9.8l.6-2.4 5-5q.6-.6 1.3 0l.5.5q.6.7 0 1.3l-5 5Z"),
 "pen-square": frame+L("M6.4 9.6l7-7M6.4 9.6h2.2"),
 "plane": B("M8 1.4q1.1 0 1.1 1.8v2.9l5.1 3.3v1.5L9.1 9.5v2.7l1.5 1.2v1L8 13.7l-2.6.7v-1l1.5-1.2V9.5l-5.1 1.4V9.4l5.1-3.3V3.2Q6.9 1.4 8 1.4Z"),
 "plus": L("M8 3v10M3 8h10"), "question-circle": B(ring)+L("M6.4 6.3a1.6 1.6 0 1 1 2.5 1.4Q8 8.2 8 9")+dots((8,11.2),r=.9),
 "quote": S("M2.6 11.4V8q0-3 3.3-3.8v1.7Q4.6 6.4 4.6 7.6h2v3.8ZM9 11.4V8q0-3 3.3-3.8v1.7Q11 6.4 11 7.6h2v3.8Z"),
 "refresh": L("M13.2 6.2A5.6 5.6 0 1 0 13.6 9M13.6 2.6v3.8H9.8"),
 "repeat": L("M3 7.4V6.2q0-1.6 1.6-1.6H13M10.6 2.2L13 4.6 10.6 7M13 8.6v1.2q0 1.6-1.6 1.6H3M5.4 9L3 11.4l2.4 2.4"),
 "rows-3": B(cut(2,2.6,12,10.8,1.6,2.4))+L("M2 6.3h12M2 9.8h12"),
 "shield-alert": B("M8 1.7l5.3 2v4Q13.3 12 8 14.3 2.7 12 2.7 7.7v-4Z")+L("M8 5v3.1")+dots((8,10.7)),
 "sliders-horizontal": L("M2 5h5.5M11.7 5H14M2 11h2.3M8.5 11H14")+B(c(9.6,5,2))+B(c(6.4,11,2)),
 "sparkles": B("M9.2 1.6L3 9.1h4L6.3 14.4 13 6.7H8.5Z"),
 "square": L("M4.4 3h7.2Q13 3 13 4.4v7.2Q13 13 11.6 13H4.4Q3 13 3 11.6V4.4Q3 3 4.4 3Z"), "star": B(star()),
 "sun": B(c(8,8,3))+L("M8 1.4v1.3M8 13.3v1.3M1.4 8h1.3M13.3 8h1.3M3.3 3.3l.9.9M11.8 11.8l.9.9M12.7 3.3l-.9.9M4.2 11.8l-.9.9"),
 "tag": B("M2.2 3.6q0-1.4 1.4-1.4h4.2l5.8 5.8q.9.9 0 1.8l-3.8 3.8q-.9.9-1.8 0L2.2 7.8Z")+dots((5.3,5.3),r=1.05),
 "trash": B("M3.5 4.3h9l-.7 8.1q-.1 1.4-1.5 1.4H5.7q-1.4 0-1.5-1.4Z")+L("M2.1 4.3h11.8M6 4.2V2.3h4v1.9M6.7 7.2v3.7M9.3 7.2v3.7"),
 "truck": B(cut(1.3,3.5,8,7.6,1.2,0))+L("M9.3 6h2.5l2.9 2.8v2.3H9.3")+dots((4.5,11.9),(11.7,11.9),r=1.65),
 "undo": L("M5.8 2.8L2.6 6l3.2 3.2M2.6 6h6.6a3.8 3.8 0 0 1 0 7.6H6"),
 "user": B(c(8,4.9,2.8))+B("M2.7 13.9q0-4 5.3-4t5.3 4Z"),
 "users": B(c(6,5.1,2.5))+B("M1.4 13.5q0-3.8 4.6-3.8t4.6 3.8Z")+L("M10.6 2.8a2.4 2.4 0 0 1 0 4.6M12.3 9.9q2.3.7 2.3 3.6"),
 "user-check": B(c(6.2,5.1,2.6))+B("M1.4 13.7q0-3.8 4.8-3.8t4.8 3.8Z")+L("M10.5 5.8l1.4 1.4 2.8-3"),
 "video-camera": B(cut(1.5,3.7,8.8,8.6,1.5,2))+B("M10.3 7.3l4.2-2.3v6l-4.2-2.3Z"),
 "wallet": B(cut(1.8,4.1,12.4,9.5,1.5,0))+L("M2.4 4.3l8.4-2.2v2M14.2 7.4h-3.6a1.5 1.5 0 0 0 0 3h3.6"),
 "x-circle": B(ring)+L("M5.9 5.9l4.2 4.2M10.1 5.9l-4.2 4.2"), "x": L("M3.8 3.8l8.4 8.4M12.2 3.8l-8.4 8.4"),
}
large = {  # 20 px controls
 "oauth-key": B(c(10.3,5.7,3.9))+L("M7.5 8.5l-5.3 5.3M4.6 11.4l2 2M2.2 13.8h0")+dots((11.3,4.7)),
 "waveform": L("M2 7v2M5 4.6v6.8M8 2.4v11.2M11 5.2v5.6M14 7v2"),
}
hues = {"briefcase":"#2f6fed","cake":"#8950f5","calendar":"#2b62e8","dumbbell":"#1b9a5c","envelope":"#2f6fed","globe":"#0e8fb3",
 "graduation-cap":"#6a62dc","heart":"#e0457b","house":"#e07a1c","package":"#b9772f","plane":"#1289c9","users":"#0f9a8b","wallet":"#2c9a4b"}

def svg(body, size, ink):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="0 0 16 16" stroke-width="1.5" '
            f'stroke-linecap="round" stroke-linejoin="round">{body.replace("INK", ink)}</svg>\n')

jobs = [(n, 16, 1, svg(b, 16, "#000")) for n, b in icons.items()]
jobs += [(n, 20, 1, svg(b, 20, "#000")) for n, b in large.items()]
jobs += [("cal-"+n, 16, 4, svg(icons[n], 16, h)) for n, h in hues.items()]
out.mkdir(exist_ok=True)
for name, _, _, text in jobs: (out / (name + ".svg")).write_text(text, "utf-8", newline="\n")

CELL, COLS = 24, 16
def sheet(scale, work):
    cells = "".join(f'<div style="position:absolute;left:{i%COLS*CELL}px;top:{i//COLS*CELL}px">{j[3].replace(chr(34)+"k"+chr(34), chr(34)+f"k{i}"+chr(34)).replace("#k)", f"#k{i})")}</div>'
                    for i, j in enumerate(jobs))
    page_file, shot = pathlib.Path(work, f"s{scale}.html"), pathlib.Path(work, f"s{scale}.png")
    page_file.write_text("<style>body{margin:0}svg{display:block}</style>" + cells, "utf-8")
    subprocess.run([browser, "--headless=new", "--disable-gpu", "--hide-scrollbars", f"--force-device-scale-factor={scale}",
        "--default-background-color=00000000", "--window-size=600,600", f"--user-data-dir={work}/p{scale}", f"--screenshot={shot}",
        page_file.as_uri()], check=True, capture_output=True, timeout=60)
    return Image.open(shot).convert("RGBA")

def pack(raw, ch):  # Same run-length format as tools/icons.mjs.
    n, res, start, i = len(raw)//ch, [], 0, 0
    cell = lambda k: raw[k*ch:(k+1)*ch]
    def literal(s, e):
        if e > s: res.append(e-s-1); res.extend(raw[s*ch:e*ch])
    while i < n:
        px, run = cell(i), 1
        while run < 64 and i+run < n and cell(i+run) == px: run += 1
        clear = not any(px)
        if run >= (2 if clear or ch == 4 else 3):
            literal(start, i); res.append((192 if clear else 128) | (run-1))
            if not clear: res.extend(px)
            i += run; start = i
        else:
            i += 1
            if i-start == 128: literal(start, i); start = i
    literal(start, i)
    return res

header = (root / "native/bitmaps.h").read_text("utf-8")
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
    sheets = {s: sheet(s, work) for s in (1, 2)}
for i, (name, size, ch, _) in enumerate(jobs):
    ident = "bitmap_" + name.replace("-", "_")
    for s in (1, 2):
        x, y = i%COLS*CELL*s, i//COLS*CELL*s
        px = sheets[s].crop((x, y, x+size*s, y+size*s)).tobytes()
        assert any(px[3::4]), name + " is empty"
        raw = px[3::4] if ch == 1 else b"".join(bytes((v*px[k+3]+127)//255 for v in (px[k+2], px[k+1], px[k])) + px[k+3:k+4] for k in range(0, len(px), 4))
        data = pack(raw, ch)
        rows = "".join("    " + ",".join(map(str, data[k:k+32])) + ",\n" for k in range(0, len(data), 32))
        header, hits = re.subn(r"(static const uint8_t " + ident + f"_{s}" + r"\[\] = \{\n)[^}]*", lambda m: m[1] + rows, header)
        assert hits == 1, name + " is not in native/bitmaps.h"
(root / "native/bitmaps.h").write_text(header.replace("// Generated by tools/icons.mjs. Do not edit.", "// Generated by tools/icons.mjs and tools/draw_icons.py. Do not edit."), "utf-8", newline="\n")
print(len(jobs), "icons drawn at 1x and 2x")
