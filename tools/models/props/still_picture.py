"""The picture of a still prop (after still.py; needs PIL): python3 tools/models/props/still_picture.py NAME [DIR]"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw
name, src = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else 'out/models-lab/props'
im = Image.open(os.path.join(src, name + '_tex.png')).convert('RGB')
# (Painted for Blender's lamps; the game's daylight wants it lighter, by about what the ruin's picture is.)
a = np.asarray(im, np.float32) / 255
m = a.mean(-1, keepdims=True)
a = np.clip(m + (a - m) * 1.15, 0, 1) * 1.3
a = np.where(a < 0.7, a, 0.7 + 0.3 * np.tanh((a - 0.7) / 0.3))
im = Image.fromarray((a * 255).round().astype(np.uint8))
path = 'game/web/models/%s.webp' % name
alpha = Image.new('L', im.size, 255)
d = ImageDraw.Draw(alpha)
marked = 0
for what, value in (('glow', 128), ('gone', 192)):
    for t in np.load(os.path.join(src, '%s_%s.npy' % (name, what))):
        d.polygon([(u * im.width, (1 - v) * im.height) for u, v in t], fill=value, outline=value)
        marked += 1
if marked:
    im.putalpha(alpha)
im.save(path, 'WEBP', quality=84, exact=True, method=6)
print(path, im.size, im.mode, os.path.getsize(path), 'bytes')
