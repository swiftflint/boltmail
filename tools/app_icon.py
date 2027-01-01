"""Export the app mark from assets/icon.svg with a local Chromium browser and Pillow.

python tools/app_icon.py [path to msedge or chrome]

This needs no Cairo or librsvg, so it also runs on Windows. tools/icons.mjs
--app makes the same files on macOS and Linux.
"""
import base64, io, pathlib, struct, subprocess, sys, tempfile
from PIL import Image

root = pathlib.Path(__file__).resolve().parent.parent
assets = root / "assets"
browser = sys.argv[1] if len(sys.argv) > 1 else r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
    page, shot = pathlib.Path(work, "icon.html"), pathlib.Path(work, "icon.png")
    page.write_text("<style>body{margin:0}svg{display:block}</style>" + (assets / "icon.svg").read_text("utf-8"), "utf-8")
    subprocess.run([browser, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=2",
                    "--default-background-color=00000000", "--window-size=1024,1024", f"--user-data-dir={work}/profile",
                    f"--screenshot={shot}", page.as_uri()], check=True, capture_output=True, timeout=60)
    master = Image.open(shot).convert("RGBA").crop((0, 0, 2048, 2048))

def icon(n):
    # Small sizes use more of the square, so the bolt stays clear.
    edge = 110 if n <= 48 else 40
    return master.crop((edge, edge, 2048 - edge, 2048 - edge)).resize((n, n), Image.LANCZOS)

def png(n):
    out = io.BytesIO()
    icon(n).save(out, "PNG", optimize=True)
    return out.getvalue()

(assets / "boltmail.png").write_bytes(png(256))
(assets / "emblem.png").write_bytes(png(256))
sizes = [16, 24, 32, 48, 64, 128, 256]
data = [png(n) for n in sizes]
offset, head = 6 + 16 * len(sizes), struct.pack("<HHH", 0, 1, len(sizes))
for n, body in zip(sizes, data):
    head += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(body), offset)
    offset += len(body)
(assets / "boltmail.ico").write_bytes(head + b"".join(data))
kinds = dict(icp4=16, icp5=32, icp6=64, ic07=128, ic08=256, ic09=512, ic10=1024, ic11=32, ic12=64, ic13=256, ic14=512)
chunk = lambda name, body: name.encode() + struct.pack(">I", len(body) + 8) + body
(assets / "Boltmail.icns").write_bytes(chunk("icns", b"".join(chunk(k, png(n)) for k, n in kinds.items())))
(assets / "boltmail.argb").write_bytes(b"".join(bytes((a, r, g, b)) if a else bytes(4) for r, g, b, a in icon(48).get_flattened_data()))
text = base64.b64encode(png(112)).decode()
(assets / "return-mark.inc").write_text("".join(f'"{text[i:i+96]}"\n' for i in range(0, len(text), 96)), "ascii", newline="\n")
