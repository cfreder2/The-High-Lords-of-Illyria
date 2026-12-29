"""The shade of a drowned woman, two metres tall: sculpted as the bear is (bear.py, whose tools these are), a long shroud, thin arms
reaching, her hair adrift as if under water, her eyes and mouth only holes. Where she thins away the game settles (kSoldierFs).

    CREATURE_OUT=out/models-lab/ghost/v1 $BPY -I tools/models/creatures/ghost.py      -> ghost.blend, ghost_color.png, previews
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Vector  # noqa: E402
from PIL import Image  # noqa: E402
from scipy import ndimage  # noqa: E402

import bear as K  # noqa: E402  (the tools: signed distances, the remesher, noise, the painter's raster)
from bear import S, U, fbm, log, nrm, smoothstep, srgb, vnoise  # noqa: E402

NAME = K.NAME = 'ghost'
rng = np.random.default_rng(11)


def chain(P, pts, r0, r1, k):
    pts = np.array(pts, float)
    n = len(pts) - 1
    for i in range(n):
        a, b = r0 + (r1 - r0) * i / n, r0 + (r1 - r0) * (i + 1) / n
        P.append(U('rc', k, a=tuple(pts[i]), b=tuple(pts[i + 1]), r1=a, r2=b))


HAIR = []                                    # (each lock's middle line, for painting and for the weights)


def prims():
    P = []
    # Head: long and narrow, the cheeks fallen in, the jaw dropped.
    P.append(U('el', 0.0, c=(-0.005, 0, 1.825), r=(0.098, 0.080, 0.105)))
    P.append(U('el', 0.04, c=(0.045, 0, 1.755), r=(0.050, 0.050, 0.085)))
    P.append(U('el', 0.025, c=(0.052, 0, 1.690), r=(0.032, 0.030, 0.026)))
    for s in (1, -1):
        P.append(U('el', 0.02, c=(0.060, s * 0.047, 1.790), r=(0.024, 0.020, 0.016)))      # cheek bones
    P.append(U('rc', 0.012, a=(0.088, 0, 1.825), b=(0.104, 0, 1.775), r1=0.009, r2=0.014))   # nose
    P.append(U('rc', 0.03, a=(-0.02, 0, 1.57), b=(0.0, 0, 1.74), r1=0.050, r2=0.042))
    # Body under wet linen.
    P.append(U('rc', 0.06, a=(-0.02, 0.150, 1.500), b=(-0.02, -0.150, 1.500), r1=0.058, r2=0.058))
    P.append(U('el', 0.07, c=(-0.015, 0, 1.36), r=(0.105, 0.150, 0.20)))
    P.append(U('el', 0.08, c=(-0.01, 0, 1.12), r=(0.092, 0.118, 0.20)))
    P.append(U('rc', 0.10, a=(-0.01, 0, 1.02), b=(-0.10, 0, 0.42), r1=0.130, r2=0.215))
    P.append(U('rc', 0.08, a=(-0.10, 0, 0.45), b=(-0.20, 0, 0.12), r1=0.205, r2=0.17))
    # Arms: bone thin, reaching; long fingers; and the sleeves' rags hanging from them.
    for s in (1, -1):
        sh, el, wr = np.array([-0.01, s * 0.185, 1.49]), np.array([0.13, s * 0.275, 1.255]), np.array([0.40, s * 0.205, 1.335])
        P.append(U('rc', 0.04, a=tuple(sh), b=tuple(el), r1=0.046, r2=0.030))
        P.append(U('rc', 0.02, a=tuple(el), b=tuple(wr), r1=0.029, r2=0.017))
        palm = wr + [0.050, -s * 0.010, 0.008]
        P.append(U('rc', 0.016, a=tuple(wr), b=tuple(palm), r1=0.017, r2=0.026))
        for f in range(4):
            out = (f - 1.5) * 0.017
            a = palm + [0.018, s * out, 0.004]
            chain(P, [a, a + [0.045, s * out * 0.5, 0.020], a + [0.085, s * out * 0.8, 0.008], a + [0.112, s * out, -0.022]], 0.0105, 0.0070, 0.006)
        a = palm + [-0.012, -s * 0.022, 0.0]
        chain(P, [a, a + [0.030, -s * 0.024, 0.012], a + [0.062, -s * 0.030, 0.008]], 0.0105, 0.0075, 0.006)
        P.append(U('el', 0.035, c=tuple((sh + el) / 2 + [0.0, 0, -0.07]), r=(0.060, 0.022, 0.13), R=K.rot_y(-25)))
        P.append(U('el', 0.030, c=tuple(el * 0.62 + wr * 0.38 + [0.0, 0, -0.10]), r=(0.095, 0.017, 0.125)))
        chain(P, [el + [0.03, 0, -0.12], el + [0.00, s * 0.01, -0.28], el + [-0.05, s * 0.02, -0.42]], 0.030, 0.012, 0.03)
    # Hair: locks from the crown and the temples, lifted and drawn back by water that is not there.
    HAIR.clear()
    for i in range(38):
        t = i / 37
        a = (t - 0.5) * 2 * 2.35                       # round the back of her head, from temple to temple
        up = rng.uniform(0.0, 1.0)
        root = np.array([-0.012 - 0.080 * math.cos(a), 0.072 * math.sin(a), 1.835 + 0.055 * up])
        way = nrm(np.array([-0.75 - 0.35 * math.cos(a), 0.62 * math.sin(a), 0.30 - 0.70 * abs(math.sin(a)) + 0.50 * up]))
        long, ph, pts = rng.uniform(0.34, 0.74), rng.uniform(0, 6.28), [root]
        for k in range(1, 8):
            q = k / 7
            pts.append(root + way * long * q + np.array([0, 0.062 * math.sin(ph + 6.4 * q) * q, 0.070 * math.sin(ph * 1.7 + 6.0 * q) * q - 0.42 * q * q * (1.15 - up)]))
        chain(P, pts, 0.024, 0.0070, 0.014)
        HAIR.append(np.array(pts))
    P.append(U('el', 0.02, c=(-0.030, 0, 1.850), r=(0.096, 0.086, 0.098)))
    # The holes in her face.
    for s in (1, -1):
        P.append(S('el', 0.010, c=(0.092, s * 0.034, 1.822), r=(0.034, 0.021, 0.019), R=K.rot_x(s * 14)))
        P.append(S('el', 0.022, c=(0.078, s * 0.058, 1.738), r=(0.030, 0.018, 0.036)))
    P.append(S('el', 0.007, c=(0.100, 0, 1.722), r=(0.040, 0.0185, 0.030)))
    return P


BONES = [('Hips', (-0.02, 0, 1.02), (-0.015, 0, 1.16), None), ('Spine', (-0.015, 0, 1.16), (-0.015, 0, 1.28), 'Hips'), ('Spine1', (-0.015, 0, 1.28), (-0.015, 0, 1.40), 'Spine'),
         ('Spine2', (-0.015, 0, 1.40), (-0.02, 0, 1.54), 'Spine1'), ('Neck', (-0.02, 0, 1.56), (0, 0, 1.70), 'Spine2'), ('Head', (0, 0, 1.70), (0.0, 0, 1.92), 'Neck'),
         ('Hair', (-0.10, 0, 1.86), (-0.34, 0, 1.92), 'Head'), ('HairTip', (-0.34, 0, 1.92), (-0.62, 0, 1.94), 'Hair'),
         ('Shroud', (-0.03, 0, 0.92), (-0.07, 0, 0.66), 'Hips'), ('Shroud1', (-0.07, 0, 0.66), (-0.12, 0, 0.40), 'Shroud'), ('Shroud2', (-0.12, 0, 0.40), (-0.22, 0, 0.0), 'Shroud1')]
for _s, _n in ((1, 'Left'), (-1, 'Right')):
    BONES += [(_n + 'Arm', (-0.01, _s * 0.185, 1.49), (0.13, _s * 0.275, 1.255), 'Spine2'), (_n + 'ForeArm', (0.13, _s * 0.275, 1.255), (0.40, _s * 0.205, 1.335), _n + 'Arm'),
              (_n + 'Hand', (0.40, _s * 0.205, 1.335), (0.56, _s * 0.19, 1.335), _n + 'ForeArm')]


def weights(V):
    """By how near each bone is, sharply; what is hair goes with the hair, what hangs with the shroud, by its height."""
    names = [b[0] for b in BONES]
    D = np.stack([K.seg_dist(V, np.array(a), np.array(b))[0] for _, a, b, _ in BONES], 1)
    x, y, z = V.T
    hair = np.min([K.seg_dist(V, h[k], h[k + 1])[0] for h in HAIR for k in range(len(h) - 1)], 0) < 0.034
    face = (x > -0.02) & (np.abs(y) < 0.09)
    hair = (hair & ~face & (z > 1.2) & (x < 0.03)) | ((z > 1.76) & (x < 0.030 + 0.6 * (z - 1.86)) & (np.abs(y) > 0.050 - 1.4 * (z - 1.83)))
    arm = np.array([n.startswith(('Left', 'Right')) for n in names])
    side = np.array([1 if n.startswith('Left') else -1 if n.startswith('Right') else 0 for n in names])
    D = D + np.where((side[None] != 0) & (side[None] * y[:, None] < 0), 9.0, 0.0)
    out = np.hypot(x + 0.015, y * 0.8)
    D[:, arm] += np.where(out < 0.125, 0.25, 0.0)[:, None]
    for n in ('Hair', 'HairTip'):
        D[:, names.index(n)] += np.where(hair, 0.0, 9.0)
    W = 1.0 / np.maximum(D, 0.012) ** 5
    # Below her waist it is all by height.
    down = (z < 1.02) & (out < 0.40) & (D[:, arm].min(1) > 0.10)
    W[down] = 0
    at = [1.02, 0.80, 0.53, 0.20]
    for k, n in enumerate(('Hips', 'Shroud', 'Shroud1', 'Shroud2')):
        w = np.interp(z, at[::-1], [1.0 if k == 3 - j else 0.0 for j in range(4)])
        W[down, names.index(n)] = w[down]
    W /= W.sum(1, keepdims=True)
    W[W < 0.04] = 0
    return names, W / W.sum(1, keepdims=True), hair


def paint(P, N, AO, hair, hands):
    linen = srgb((0.60, 0.66, 0.68)) * (0.80 + 0.36 * fbm(P * [9, 9, 2.2], 4, 5))[:, None]
    stain = smoothstep(0.45, 0.70, fbm(P * 3.1, 4, 9)) * smoothstep(1.5, 0.5, P[:, 2])
    c = linen + (srgb((0.36, 0.43, 0.38)) - linen) * (0.62 * stain)[:, None]
    skin = srgb((0.76, 0.82, 0.83)) * (0.86 + 0.22 * fbm(P * 26, 3, 7))[:, None]
    c = c + (skin - c) * hands[:, None]
    strand = 0.62 + 0.6 * vnoise(np.c_[P[:, 0] * 14, P[:, 1] * 130, P[:, 2] * 130], 13)
    c = c + (srgb((0.36, 0.42, 0.44)) * strand[:, None] - c) * hair[:, None]
    for s in (1, -1):
        d = np.linalg.norm((P - [0.082, s * 0.034, 1.822]) / [0.035, 0.022, 0.020], axis=1)
        c *= (1 - 0.96 * smoothstep(1.35, 0.80, d))[:, None]
        tear = smoothstep(0.012, 0.004, np.abs(P[:, 1] - s * (0.036 + 0.010 * np.sin(P[:, 2] * 60)))) * smoothstep(1.70, 1.74, P[:, 2]) * smoothstep(1.82, 1.80, P[:, 2]) * (P[:, 0] > 0.03)
        c *= (1 - 0.45 * tear)[:, None]
    d = np.linalg.norm((P - [0.085, 0, 1.722]) / [0.040, 0.020, 0.032], axis=1)
    c *= (1 - 0.96 * smoothstep(1.25, 0.80, d))[:, None]
    return np.clip(c * (0.30 + 0.78 * np.clip(AO, 0, 1) ** 1.1)[:, None] * (0.90 + 0.14 * N[:, 2])[:, None], 0, 1)


def main():
    K.reset_scene()
    K.PRIMS = prims()
    ob = K.build_base_mesh(h=0.0088, lo=(-0.85, -0.50, -0.03), hi=(0.70, 0.50, 2.12))
    V, T, E = K.mesh_arrays(ob.data)
    N = K.vertex_normals(V, T)
    # Folds in the linen: they run down her, deeper toward the hem, which is torn to points.
    x, y, z = V.T
    a = np.arctan2(y, x + 0.06)
    body = smoothstep(1.46, 1.20, z) * (np.hypot(x + 0.05, y) < 0.36) * (np.hypot(np.maximum(x - 0.10, 0), 0) < 0.16)
    wav = np.sin(a * 11 + 3.0 * fbm(np.c_[np.cos(a), np.sin(a), z * 0.9] * 1.6, 3, 3) + 1.5 * z) + 0.5 * np.sin(a * 23 + 5 * z + 4 * fbm(V * 2, 2, 4))
    V = V + N * (body * wav * (0.006 + 0.026 * smoothstep(1.2, 0.3, z)))[:, None]
    ob.data.vertices.foreach_set('co', V.astype(np.float32).ravel())
    ob.data.update()
    K.apply_modifier_copy(ob, 'DECIMATE', decimate_type='COLLAPSE', ratio=9400 / len(T), use_collapse_triangulate=True)
    V, F, _ = K.mesh_arrays(ob.data)
    log('tris', len(F))
    N = K.vertex_normals(V, F)
    names, W, hair = weights(V)
    me = K.mesh_from_arrays(NAME, V, F)
    ob.data = me
    ob.name = NAME
    # (Unwrapped as a smoother body than she is, so that the pieces of her picture are few and large.)
    A, deg = K.adjacency(len(V), np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]))
    plain = V.copy()
    for _ in range(10):
        plain = plain + 0.5 * ((A @ plain) / deg[:, None] - plain)
    me.vertices.foreach_set('co', plain.astype(np.float32).ravel())
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(80), island_margin=0.005, area_weight=0.0, scale_to_bounds=True)
    bpy.ops.object.mode_set(mode='OBJECT')
    me.vertices.foreach_set('co', V.astype(np.float32).ravel())
    me.update()
    uv = np.zeros(len(me.loops) * 2)
    me.uv_layers.active.data.foreach_get('uv', uv)
    AO = K.vertex_ao(V, N, F, extra_ground=False, rays=32, maxd=0.35)
    AO = np.where(AO < 0.12, 0.6, AO)               # (a corner that lies under its neighbour's skin sees nothing: not shade)
    for _ in range(3):
        AO = 0.5 * AO + 0.5 * (A @ AO) / deg
    tri, bary = K.rasterize(uv.reshape(-1, 3, 2), 2048)
    cov = tri >= 0
    ti, bw = tri[cov], bary[cov].astype(float)
    mix = lambda A: (A[F[ti]] * (bw[:, :, None] if A.ndim == 2 else bw)).sum(1)
    hands = np.maximum(W[:, names.index('LeftHand')], W[:, names.index('RightHand')]) + (V[:, 2] > 1.60) * ~hair
    img = np.zeros((2048, 2048, 3))
    img[cov] = paint(mix(V), nrm(mix(N)), mix(AO), np.clip(mix(hair.astype(float)), 0, 1), np.clip(mix(hands), 0, 1))
    _, (iy, ix) = ndimage.distance_transform_edt(~cov, return_indices=True)
    path = os.path.join(K.HERE, NAME + '_color.png')
    Image.fromarray((np.clip(img[iy, ix], 0, 1) * 255 + 0.5).astype(np.uint8)).save(path)
    im = bpy.data.images.load(path)
    im.pack()
    mat = bpy.data.materials.new(NAME + '_mat')
    mat.use_nodes = True
    tx = mat.node_tree.nodes.new('ShaderNodeTexImage')
    tx.image = im
    mat.node_tree.links.new(tx.outputs['Color'], mat.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
    me.materials.append(mat)
    ad = bpy.data.armatures.new(NAME + '_rig')
    arm = bpy.data.objects.new(NAME + '_rig', ad)
    bpy.context.scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    made = {}
    for n, h, t, par in BONES:
        b = made[n] = ad.edit_bones.new(n)
        b.head, b.tail = Vector(h), Vector(t)
        if par:
            b.parent = made[par]
    bpy.ops.object.mode_set(mode='OBJECT')
    ob.parent = arm
    ob.modifiers.new('rig', 'ARMATURE').object = arm
    for k, n in enumerate(names):
        g = ob.vertex_groups.new(name=n)
        for i in np.nonzero(W[:, k])[0]:
            g.add([int(i)], float(W[i, k]), 'REPLACE')
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(K.HERE, NAME + '.blend'), compress=True)
    cam, sun, rim = K.setup_render()
    for nm, az, el in (('quarter', -40, 12),):
        K.render_view(os.path.join(K.HERE, 'ghost_%s.png' % nm), V[::5], az, el, cam, sun, rim)
    K.render_view(os.path.join(K.HERE, 'ghost_side.png'), V[V[:, 2] > 1.45], -35, 5, cam, sun, rim)


if __name__ == '__main__':
    main()
