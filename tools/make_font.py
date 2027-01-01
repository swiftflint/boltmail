"""Build Boltmail Sans from the OFL-licensed base fonts in assets/fonts/source.

pip install fonttools, then python tools/make_font.py

Changes: every round dot (i, j, punctuation, accents) gets the diagonal "bolt
cut" of the icons and app mark, and l has a tail so that l, I and 1 differ.
Digits share one width, so times and counts line up.
"""
import pathlib
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.ttLib import TTFont

fonts = pathlib.Path(__file__).resolve().parent.parent / "assets/fonts"

def bounds(contour):
    points = [p for _, args in contour for p in args]
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)

def area(contour):
    points = [args[-1] for _, args in contour if args]
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(points, points[1:] + points[:1]))

def cut_dot(contour, others):
    """Return a cut square for a round dot, or None for any other contour."""
    if [op for op, _ in contour] != ["moveTo"] + ["curveTo"] * 4 + ["closePath"]: return None
    x0, y0, x1, y1 = bounds(contour)
    w, h = x1 - x0, y1 - y0
    if not (110 <= w <= 480 and .85 <= w / h <= 1.18): return None
    for other in others:  # Leave rings, percent signs and other counters alone.
        a, b, c, d = bounds(other)
        if other is not contour and (a <= x0 and b <= y0 and c >= x1 and d >= y1 or x0 <= a and y0 <= b and x1 >= c and y1 >= d): return None
    # A square of the same ink, still centred on the dot and sitting on the baseline.
    inset = round(w * .045)
    x0, x1, y1 = x0 + inset, x1 - inset, y1 - 2 * inset
    if y0 < 0 and y0 > -40: y0, y1 = 0, y1 - y0
    k = round((x1 - x0) * .44)
    points = [(x0, y0), (x1, y0), (x1, y1 - k), (x1 - k, y1), (x0, y1)]
    if area(contour) < 0: points.reverse()
    return [("moveTo", (points[0],))] + [("lineTo", (p,)) for p in points[1:]] + [("closePath", ())]

def record_ok(code): return code < 0x180 and chr(code).isalnum()

for style in ("Regular", "Medium", "SemiBold"):
    font = TTFont(fonts / f"source/Base-{style}.otf")
    glyphs, cff = font.getGlyphSet(), font["CFF "].cff
    top, changed = cff.topDictIndex[0], 0
    for name in font.getGlyphOrder():
        pen = DecomposingRecordingPen(glyphs)
        glyphs[name].draw(pen)
        contours, edited = [], False
        for op, args in pen.value:
            if op == "moveTo": contours.append([])
            contours[-1].append((op, args))
        before = list(contours)
        for i, contour in enumerate(before):
            if (dot := cut_dot(contour, before)): contours[i], edited = dot, True
        if not edited: continue
        private = top.CharStrings[name].private
        width = font["hmtx"][name][0]
        draw = T2CharStringPen(None if width == private.defaultWidthX else width - private.nominalWidthX, glyphs)
        for contour in contours:
            for op, args in contour: getattr(draw, op)(*args)
        top.CharStrings[name] = draw.getCharString(private=private, globalSubrs=cff.GlobalSubrs)
        changed += 1
    gsub, tails = font["GSUB"].table, {}
    for record in gsub.FeatureList.FeatureRecord:
        if record.FeatureTag not in ("cv03", "tnum"): continue
        for i in record.Feature.LookupListIndex:
            for table in gsub.LookupList.Lookup[i].SubTable:
                tails.update(getattr(getattr(table, "ExtSubTable", table), "mapping", {}))
    for table in font["cmap"].tables:
        for code, name in list(table.cmap.items()):
            if record_ok(code): table.cmap[code] = tails.get(name, name)
    family = "Boltmail Sans" + ("" if style == "Regular" else " " + style)
    postscript = "BoltmailSans-" + style
    names = {1: family, 3: "Boltmail Sans " + style + " 1.0", 4: "Boltmail Sans " + style, 5: "Version 1.000", 6: postscript,
             16: "Boltmail Sans", 18: "Boltmail Sans " + style, 10: "Interface font of Boltmail, with cut dots and a tailed l."}
    for record in list(font["name"].names):
        if record.nameID in names and (record.nameID != 16 or style != "Regular"): record.string = names[record.nameID]
        elif record.nameID in (8, 9, 11, 12): font["name"].names.remove(record)
        elif record.nameID == 0: record.string = "Copyright 2027 The Boltmail Authors. " + str(record)
    font["name"].setName(names[10], 10, 3, 1, 0x409)
    cff.fontNames[0] = postscript
    top.FullName, top.FamilyName = "Boltmail Sans " + style, "Boltmail Sans"
    font.save(fonts / f"BoltmailSans-{style}.otf")
    print(style, changed, "glyphs with cut dots")
