"""The archers' headgear, from its own models: each thinned to three levels of detail, its picture drawn afresh at a size that the
corner of their texture holds, for hair3d.py to fit on their heads.

    $BPY -I tools/models/soldiers/hats3d.py [--work ~/Downloads/tripo_work]

Reads WORK/hats/NAME/plain.glb (Tripo's, uncompressed); writes WORK/hats/hats.npz and hats.webp (colour above, normals below)."""
import math
import os
import sys

import bpy
import numpy as np

WORK = os.path.expanduser(sys.argv[sys.argv.index('--work') + 1] if '--work' in sys.argv else '~/Downloads/tripo_work')
HATS = ('cap', 'hood', 'coif', 'bycocket')
SIDE = 256                                    # each one's picture
FACES = (850, 420, 130)


def only(o):
    bpy.ops.object.select_all(action='DESELECT')
    o.select_set(True)
    bpy.context.view_layer.objects.active = o


def thin(src, faces, name):
    o = src.copy()
    o.data = src.data.copy()
    o.name = name
    bpy.context.scene.collection.objects.link(o)
    only(o)
    m = o.modifiers.new('d', 'DECIMATE')
    m.ratio = min(1.0, faces / len(o.data.polygons))
    m.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier='d')
    return o


def main():
    out, page = {}, np.zeros((SIDE * 4, SIDE * 2, 4), np.float32)
    for k, name in enumerate(HATS):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        bpy.ops.import_scene.gltf(filepath=os.path.join(WORK, 'hats', name, 'plain.glb'))
        src = next(o for o in bpy.data.objects if o.type == 'MESH')
        only(src)
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        # Its seams closed, so that it thins as one skin.
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.mesh.remove_doubles(threshold=1e-4)
        bpy.ops.object.mode_set(mode='OBJECT')
        # What is thinned is a smooth skin over it, its ribs and stitches left to the picture of its normals: few pieces to lay flat.
        soft = thin(src, 1e9, 'soft')
        if name == 'hood':
            only(soft)
            bpy.ops.object.mode_set(mode='EDIT')
            bpy.ops.mesh.select_all(action='SELECT')
            bpy.ops.mesh.bisect(plane_co=(0, 0, 0.50), plane_no=(-0.25, 0, 1), clear_inner=True)
            bpy.ops.object.mode_set(mode='OBJECT')
        # (Thin cloth is thickened first, or the skin has holes; the hood's cape, which his quiver would go through, is left off.)
        for kind, says in ((('SOLIDIFY', dict(thickness=0.030, offset=0.0)),) if name in ('hood', 'coif') else ()) + (('REMESH', dict(mode='VOXEL', voxel_size=0.014)), ('CORRECTIVE_SMOOTH', dict(factor=0.6, iterations=6, use_only_smooth=True))):
            m = soft.modifiers.new('x', kind)
            for key, value in says.items():
                setattr(m, key, value)
            bpy.ops.object.modifier_apply(modifier='x')
        fine = thin(soft, FACES[0], 'fine')
        # Of what came apart only the hat (its feather is too thin for the skin).
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.separate(type='LOOSE')
        bpy.ops.object.mode_set(mode='OBJECT')
        bits = sorted(bpy.context.selected_objects, key=lambda o: -len(o.data.polygons))
        for o in bits[1:]:
            bpy.data.objects.remove(o)
        fine = bits[0]
        only(fine)
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.uv.smart_project(angle_limit=math.radians(80), island_margin=0.008, area_weight=0.6)
        bpy.ops.object.mode_set(mode='OBJECT')
        bpy.ops.object.shade_smooth()
        s = bpy.context.scene
        s.render.engine = 'CYCLES'
        s.cycles.samples = 8
        bake = s.render.bake
        bake.use_selected_to_active, bake.cage_extrusion, bake.max_ray_distance, bake.margin = True, 0.03, 0.07, 24
        bake.use_pass_direct = bake.use_pass_indirect = False
        mat = bpy.data.materials.new('m')
        mat.use_nodes = True
        fine.data.materials.clear()
        fine.data.materials.append(mat)
        got = {}
        for kind in ('DIFFUSE', 'NORMAL'):
            img = bpy.data.images.new(kind, SIDE * 2, SIDE * 2)
            img.colorspace_settings.name = 'sRGB' if kind == 'DIFFUSE' else 'Non-Color'
            node = mat.node_tree.nodes.new('ShaderNodeTexImage')
            node.image = img
            mat.node_tree.nodes.active = node
            only(fine)
            src.select_set(True)
            bpy.ops.object.bake(type=kind)
            a = np.array(img.pixels[:], np.float32).reshape(SIDE * 2, SIDE * 2, 4)[::-1]
            got[kind] = a.reshape(SIDE, 2, SIDE, 2, 4).mean((1, 3))
        x, y = k % 2 * SIDE, k // 2 * SIDE
        # Grey, and as light as the rest of them on the whole: the game dyes it (kSoldierFs).
        lum = got['DIFFUSE'][..., :3] @ np.array([0.30, 0.59, 0.11], np.float32)
        lit = lum[lum > 0.12]
        page[y:y + SIDE, x:x + SIDE, :3] = np.clip(0.42 * lum / lit.mean(), 0.05, 0.95)[..., None]
        page[y + 2 * SIDE:y + 3 * SIDE, x:x + SIDE, :2] = got['NORMAL'][..., :2]
        page[y + 2 * SIDE:y + 3 * SIDE, x:x + SIDE, 2] = 0.88
        for level, faces in enumerate(FACES):
            o = fine if level == 0 else thin(fine, faces, 'l%d' % level)
            me = o.data
            me.calc_loop_triangles()
            loops = np.array([t.loops for t in me.loop_triangles]).reshape(-1)
            vi = np.array([lp.vertex_index for lp in me.loops])[loops]
            P = np.array([v.co for v in me.vertices])[vi]
            N = np.array([v.normal for v in me.vertices])[vi]
            uv = np.array([d.uv for d in me.uv_layers.active.data])[loops]
            uv = np.stack([(x + uv[:, 0] * SIDE) / (SIDE * 2), (y + (1 - uv[:, 1]) * SIDE) / (SIDE * 2)], 1)
            rows, T = np.unique(np.round(np.concatenate([P, N, uv], 1), 5), axis=0, return_inverse=True)
            out['%s%d' % (name, level)], out['%s%dt' % (name, level)] = rows, T.reshape(-1, 3)
            print('hats3d', name, level, len(rows), len(T) // 3, flush=True)
    page[..., 3] = 1
    np.savez_compressed(os.path.join(WORK, 'hats', 'hats.npz'), **out)
    from PIL import Image
    Image.fromarray(np.round(np.clip(page, 0, 1) * 255).astype(np.uint8)).save(os.path.join(WORK, 'hats', 'hats.webp'), lossless=True)


main()
