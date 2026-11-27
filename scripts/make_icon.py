"""Generates assets/icon.png: a pixel-art night scene with fireflies, a campfire and a Zzz."""
import random
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

S = 64          # logical pixels
SCALE = 8       # 512 x 512 output
rng = random.Random(7)

base = Image.new("RGBA", (S, S))
d = ImageDraw.Draw(base)

# Night sky gradient.
for y in range(S):
    t = y / (S - 1)
    c = (int(14 + 20 * t), int(18 + 30 * t), int(48 + 30 * t), 255)
    d.line([(0, y), (S, y)], fill=c)
# Stars.
for _ in range(26):
    x, y = rng.randrange(S), rng.randrange(0, 34)
    b = rng.choice([150, 190, 230])
    d.point((x, y), fill=(b, b, min(255, b + 20), 255))

# Ground: grass top, dirt below.
for x in range(S):
    h = 46 + (1 if (x // 5) % 3 == 0 else 0)
    d.line([(x, h), (x, S)], fill=(92, 64, 44, 255))
    d.line([(x, h), (x, h + 2)], fill=(70, 128, 52, 255))
    if rng.random() < 0.35:
        d.line([(x, h - rng.randint(1, 3)), (x, h)], fill=(84, 150, 60, 255))
# Flowers.
for fx, col in [(6, (230, 70, 70)), (13, (240, 220, 80)), (52, (120, 150, 255)), (58, (240, 240, 240))]:
    d.line([(fx, 42), (fx, 46)], fill=(70, 130, 50, 255))
    d.point((fx, 41), fill=col + (255,))

# Campfire: logs and flame.
d.rectangle([24, 44, 39, 46], fill=(98, 66, 38, 255))
d.rectangle([26, 42, 37, 43], fill=(120, 82, 48, 255))
flame = [(31, 34), (32, 33), (30, 36), (33, 36), (29, 39), (34, 39), (31, 38), (32, 37)]
d.polygon([(27, 42), (31, 31), (33, 32), (36, 42)], fill=(255, 140, 40, 255))
d.polygon([(29, 42), (32, 34), (34, 42)], fill=(255, 210, 90, 255))
d.point((32, 39), fill=(255, 245, 200, 255))

glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
g = ImageDraw.Draw(glow)
# Embers rising from the fire.
for ex, ey in [(30, 27), (34, 23), (31, 18), (35, 14)]:
    g.point((ex, ey), fill=(255, 170, 70, 255))
# Fireflies.
for fx, fy in [(10, 30), (18, 22), (48, 26), (55, 34), (43, 36), (8, 16)]:
    g.ellipse([fx - 2, fy - 2, fx + 2, fy + 2], fill=(200, 255, 90, 90))
    g.point((fx, fy), fill=(246, 255, 200, 255))
glow_big = glow.resize((S * SCALE, S * SCALE), Image.NEAREST)
halo = glow_big.filter(ImageFilter.GaussianBlur(10))

img = base.resize((S * SCALE, S * SCALE), Image.NEAREST)
img.alpha_composite(halo)
img.alpha_composite(halo)
img.alpha_composite(glow_big)

# "Zzz" in the top right, pixel strokes.
z = ImageDraw.Draw(img)
def letter(x, y, s, w):
    pts = [((x, y), (x + s, y)), ((x + s, y), (x, y + s)), ((x, y + s), (x + s, y + s))]
    for a, b in pts:
        z.line([a, b], fill=(20, 24, 34, 200), width=w + 6)
    for a, b in pts:
        z.line([a, b], fill=(255, 255, 255, 255), width=w)
letter(330, 60, 70, 14)
letter(420, 40, 46, 10)
letter(470, 26, 28, 7)

out = Path(sys.argv[1])
img.save(out)
print(out, img.size)
