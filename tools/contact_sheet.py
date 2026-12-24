"""Crop Azahar captures to the two 3DS screens and tile them into one contact sheet.

Usage: python tools/contact_sheet.py OUT.png SHOT.png [SHOT_1.png ...] [--cols N] [--labels]
The crop is the screens' area of the Azahar window (x 0.28-0.72, y 0.06-0.96 of the capture), as used by hand before.
"""
import sys
from PIL import Image, ImageDraw


def crop(img):
    w, h = img.size
    return img.crop((int(w * 0.28), int(h * 0.06), int(w * 0.72), int(h * 0.96)))


def main(argv):
    cols, labels, paths = 4, False, []
    i = 0
    while i < len(argv):
        if argv[i] == "--cols": cols = int(argv[i + 1]); i += 2; continue
        if argv[i] == "--labels": labels = True; i += 1; continue
        paths.append(argv[i]); i += 1
    if len(paths) < 2:
        print(__doc__); return 2
    out, shots = paths[0], paths[1:]
    tiles = [crop(Image.open(p).convert("RGB")) for p in shots]
    tw, th = tiles[0].size
    scale = min(1.0, 480 / tw)                      # keep a sheet readable but not huge
    tw, th = int(tw * scale), int(th * scale)
    cols = max(1, min(cols, len(tiles)))
    rows = (len(tiles) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * tw + (cols + 1) * 4, rows * th + (rows + 1) * 4), (24, 24, 24))
    d = ImageDraw.Draw(sheet)
    for n, t in enumerate(tiles):
        x, y = 4 + (n % cols) * (tw + 4), 4 + (n // cols) * (th + 4)
        sheet.paste(t.resize((tw, th), Image.LANCZOS), (x, y))
        if labels: d.text((x + 4, y + 2), str(n), fill=(255, 255, 0))
    sheet.save(out)
    print("sheet: %s (%d shots)" % (out, len(tiles)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
