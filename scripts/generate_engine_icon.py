#!/usr/bin/env python3
"""Generate the GEngine brand icon used by the welcome screen and Windows packaging."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "branding"
OUT.mkdir(parents=True, exist_ok=True)

S = 512
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
gradient = Image.new("RGBA", (S, S), (0, 0, 0, 0))
gd = ImageDraw.Draw(gradient)
top = (74, 166, 245, 255)
bottom = (74, 82, 205, 255)
for y in range(S):
    t = y / (S - 1)
    c = tuple(int(top[i] * (1 - t) + bottom[i] * t) for i in range(3)) + (255,)
    gd.line([(0, y), (S, y)], fill=c)

mask = Image.new("L", (S, S), 0)
md = ImageDraw.Draw(mask)
md.rounded_rectangle((10, 10, S - 10, S - 10), radius=112, fill=255)
img.paste(gradient, (0, 0), mask)

# Soft inner glow / top gloss.
glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
gdraw = ImageDraw.Draw(glow)
gdraw.ellipse((70, -120, 442, 210), fill=(255, 255, 255, 34))
glow = glow.filter(ImageFilter.GaussianBlur(34))
img.alpha_composite(glow)

d = ImageDraw.Draw(img)
# Node links.
top_node = (158, 192)
bottom_node = (158, 320)
tri_top = (248, 176)
tri_bottom = (248, 336)
tri_right = (360, 256)
d.line([top_node, tri_top], fill=(255, 255, 255, 150), width=14)
d.line([bottom_node, tri_bottom], fill=(255, 255, 255, 150), width=14)
# Input nodes.
for p in (top_node, bottom_node):
    d.ellipse((p[0] - 18, p[1] - 18, p[0] + 18, p[1] + 18), fill=(255, 255, 255, 238))
    d.ellipse((p[0] - 7, p[1] - 7, p[0] + 7, p[1] + 7), fill=(76, 139, 226, 255))
# Play triangle.
d.polygon([tri_top, tri_bottom, tri_right], fill=(255, 255, 255, 248))
# Crisp outer edge.
d.rounded_rectangle((10, 10, S - 10, S - 10), radius=112, outline=(255, 255, 255, 58), width=4)

png = OUT / "ge-icon.png"
img.save(png)
ico = OUT / "ge-icon.ico"
img.resize((256, 256), Image.LANCZOS).save(
    ico,
    sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
)
print(png)
print(ico)
