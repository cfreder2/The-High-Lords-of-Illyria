"""still: a finished prop (its .blend and _tex.png, by mill/well/wreck/cave/hoard/cache.py) written as the game's still model:
game/web/models/<name>.bin ("IMDL", as tools/models/ruin.py describes it; in metres, foot at 0) and <name>.webp. What glows (the well's
water) and what goes when the place is taken (gold, a book) are told by the picture's alpha: a half, three quarters; whole elsewhere.
    ~/Downloads/tripo_work/venv/bin/python -I tools/models/props/still.py NAME [--from out/models-lab/props] [--size 1024]"""
import argparse, math, os, struct, sys
import numpy as np
import bpy, bmesh

HERE = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument('name')
ap.add_argument('--from', dest='src', default='out/models-lab/props')
ap.add_argument('--out', default='game/web/models')
ap.add_argument('--angle', type=float, default=35)
a = ap.parse_args()

bpy.ops.wm.open_mainfile(filepath=os.path.join(os.path.abspath(a.src), a.name + '.blend'))
ob = bpy.data.objects[a.name]
me = ob.data
glow = {i for i, m in enumerate(me.materials) if m and m.name.startswith('glow')}
bm = bmesh.new()
bm.from_mesh(me)
bmesh.ops.triangulate(bm, faces=bm.faces[:])
bm.to_mesh(me)
me.shade_smooth()
me.set_sharp_from_angle(angle=math.radians(a.angle))
uv = me.uv_layers.active.data
normals = me.corner_normals
gone = me.attributes.get('gone')
index, verts, tris, shining, taken = {}, [], [], [], []
for p in me.polygons:
    if p.material_index in glow:
        shining.append([(uv[li].uv[0], uv[li].uv[1]) for li in p.loop_indices])
    if gone and gone.data[p.index].value:
        taken.append([(uv[li].uv[0], uv[li].uv[1]) for li in p.loop_indices])
    for li in p.loop_indices:
        vi = me.loops[li].vertex_index
        n = tuple(max(-127, min(127, round(c * 127))) for c in normals[li].vector)
        u, v = uv[li].uv
        key = (vi, n, max(0, min(65535, round(u * 65535))), max(0, min(65535, round((1 - v) * 65535))))
        if key not in index:
            index[key] = len(verts)
            co = me.vertices[vi].co
            verts.append((co.x, co.y, co.z) + n + key[2:])
        tris.append(index[key])
if len(verts) > 65535:
    sys.exit('too many vertices: %d' % len(verts))
P = np.array([v[:3] for v in verts])
lo, hi = P.min(0), P.max(0)
path = os.path.join(a.out, a.name + '.bin')
with open(path, 'wb') as f:
    f.write(b'IMDL' + struct.pack('<III', 1, len(verts), len(tris)) + struct.pack('<6f', *lo, *hi))
    for v in verts:
        f.write(struct.pack('<3f3bb2H', v[0], v[1], v[2], v[3], v[4], v[5], 0, v[6], v[7]))
    f.write(struct.pack('<%dH' % len(tris), *tris))
for what, faces in (('glow', shining), ('gone', taken)):
    np.save(os.path.join(a.src, '%s_%s.npy' % (a.name, what)), np.array(faces, np.float32).reshape(-1, 3, 2))
print('%s: %d vertices, %d triangles, %d bytes; %s %s' % (path, len(verts), len(tris) // 3, os.path.getsize(path), np.round(lo, 2), np.round(hi, 2)))
