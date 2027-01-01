"""The digging, in Blender, to be shaped by hand.

  dig.py build out/dig/dig.blend [--type heavy_infantry] [--preview dir]    lays the game's stroke out as a scene
  dig.py take  out/dig/dig.blend                                            writes what was changed into game/render/dig_strokes.h

Run it with a Python that has bpy (Blender 5.1). Four things in the scene are to be moved, and they are what the game reads, for every
kind of soldier: HIPS, CHEST, SPADE and FRONT HAND. The arms and the legs follow by themselves, as in the game."""
import bpy, json, math, os, re, subprocess, sys
from mathutils import Matrix, Vector, Quaternion

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TABLE = os.path.join(ROOT, "game/render/dig_strokes.h")
TRUNK, HEAD, UAL, FAL, UAR, FAR, THL, SHL, THR, SHR = range(10)
WEAPON, SHIELD = 23, 24
CONTROLS = ["HIPS", "CHEST", "SPADE", "FRONT HAND"]


def strokes():
    rows = []
    for line in open(TABLE):
        if line.strip().startswith("{") and "f," in line:
            code, _, note = line.partition("//")
            n = [float(x) for x in re.findall(r"-?\d+(?:\.\d+)?", code)]
            rows.append((n, note.strip()))
    return rows  # when, edge 3, shaft 3, low, tilt, lean, turn, sink, on, over, load


def dump(kind, work):
    exe, out = os.path.join(work, "dump"), os.path.join(work, kind + ".json")
    lib = lambda p: os.path.join(ROOT, "build-play", p)
    subprocess.run(["clang++", "-std=c++20", "-O1", "-I" + ROOT + "/game/include", "-I" + ROOT + "/engine/sim/include", ROOT + "/tools/dig/dump.cpp", lib("game/libillyria_figures.a"),
                    lib("game/libillyria_game.a"), lib("engine/sim/libillyria_sim.a"), "-o", exe], check=True)
    subprocess.run([exe, f"{ROOT}/game/web/models/{kind}.bin", out], check=True)
    return json.load(open(out))


def game_matrix(frame, bone):
    p = frame["pose"][bone * 12: bone * 12 + 12]
    return Matrix((p[0:4], p[4:8], p[8:12], (0, 0, 0, 1)))


def spade_matrix(edge, butt, face):
    """Its bone lies from the edge of the blade up the shaft; its z the way the hollow faces."""
    y = (butt - edge).normalized()
    z = (face - y * face.dot(y)).normalized()
    x = y.cross(z)
    return Matrix(((x.x, y.x, z.x, edge.x), (x.y, y.y, z.y, edge.y), (x.z, y.z, z.z, edge.z), (0, 0, 0, 1)))


def material(name, colour=None, image=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Roughness"].default_value = 0.8
    if image:
        t = m.node_tree.nodes.new("ShaderNodeTexImage")
        t.image = bpy.data.images.load(image)
        t.image.pack()
        # (His cloth is grey, and marked in the picture's alpha: the game dyes it to his side's colour. Blue here.)
        t.image.alpha_mode = "CHANNEL_PACKED"
        mix = m.node_tree.nodes.new("ShaderNodeMix"); mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
        mix.inputs[7].default_value = (0.05, 0.16, 0.85, 1)
        turn = m.node_tree.nodes.new("ShaderNodeMath"); turn.operation = "MULTIPLY_ADD"; turn.inputs[1].default_value, turn.inputs[2].default_value = -4, 4  # (255: none, 191: cloth)
        m.node_tree.links.new(t.outputs["Alpha"], turn.inputs[0]); m.node_tree.links.new(turn.outputs[0], mix.inputs[0])
        m.node_tree.links.new(t.outputs["Color"], mix.inputs[6]); m.node_tree.links.new(mix.outputs[2], b.inputs["Base Color"])
    else:
        b.inputs["Base Color"].default_value = (*colour, 1)
        m.diffuse_color = (*colour, 1)
    return m


def spade_mesh(long):
    v, f = [], []
    at, half = (0, 0.05, 0.13, 0.30, 0.325), (0.018, 0.075, 0.108, 0.112, 0.100)
    for a, h in zip(at, half):
        for c in range(-2, 3): v.append((0.5 * c * h * -1, a, 0.026 * (0.5 * c) ** 2))
    for k in range(4):
        for c in range(4): i = k * 5 + c; f.append((i, i + 5, i + 6, i + 1))
    blade = len(f)
    def rod(a, b, r):
        a, b = Vector(a), Vector(b); d = (b - a).normalized(); u = d.orthogonal().normalized(); w = d.cross(u); s = len(v)
        for p in (a, b):
            for k in range(8): v.append(tuple(p + (u * math.cos(k * math.pi / 4) + w * math.sin(k * math.pi / 4)) * r))
        for k in range(8): f.append((s + k, s + (k + 1) % 8, s + 8 + (k + 1) % 8, s + 8 + k))
        f.append(tuple(range(s, s + 8))), f.append(tuple(range(s + 8, s + 16)))
    rod((0, 0.2, 0.01), (0, long, 0.01), 0.018)
    rod((-0.065, long, 0.01), (0.065, long, 0.01), 0.019)
    me = bpy.data.meshes.new("spade"); me.from_pydata(v, [], f); me.update()
    me.materials.append(material("iron", (0.30, 0.30, 0.33))), me.materials.append(material("wood", (0.33, 0.20, 0.10)))
    for i, p in enumerate(me.polygons): p.material_index = 0 if i < blade else 1
    return me


def low_of(sc, pb, h, f):
    sc.frame_set(f)
    s = pb["SPADE"].matrix
    return (pb["FRONT HAND"].matrix.translation + pb["FRONT HAND"].matrix.col[1].to_3d().normalized() * pb["hand.L"].bone.length - s.translation).dot(s.col[1].to_3d().normalized()) / h


def build(path, kind, preview):
    work = os.path.dirname(os.path.abspath(path))
    os.makedirs(work, exist_ok=True)
    d = dump(kind, work)
    rows = strokes()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.fps, sc.frame_start, sc.frame_end = 40, 0, 99
    cuts, root, frames, limbs = d["cuts"], d["rootOf"], d["frames"], d["limbs"]
    joint = lambda part: Vector(cuts[root[part]][2:5])
    hips = (joint(THL) + joint(THR)) / 2
    h = 0.5 * (joint(UAL).z + joint(UAR).z) / 1.5
    first = [game_matrix(frames[0], k) for k in range(d["bones"])]

    # The bones, as he stands made.
    arm = bpy.data.armatures.new("rig")
    rig = bpy.data.objects.new("SOLDIER RIG", arm)
    sc.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    def bone(name, head, tail, parent=None, deform=True, up=None):
        b = arm.edit_bones.new(name)
        b.head, b.tail, b.use_deform = head, tail, deform
        if parent: b.parent = arm.edit_bones[parent]
        if up is not None: b.align_roll(Vector(up))
        return b
    bone("HIPS", hips, hips + Vector((0, 0, 0.18)), up=(1, 0, 0))
    bone("CHEST", hips, joint(HEAD) - Vector((0, 0, 0.12)), "HIPS", up=(1, 0, 0))
    bone("head", joint(HEAD), joint(HEAD) + Vector((0, 0, 0.3)), "CHEST", up=(1, 0, 0))
    # His back between the two takes its share of the bend, as the game's bones do.
    shares = sorted({round(max(c[5], 0.18), 2) for c in cuts if c[0] == TRUNK} - {1.0})
    for w in shares: bone(f"back {w}", hips, joint(HEAD) - Vector((0, 0, 0.12)), "HIPS", up=(1, 0, 0))
    arms = {}
    for s, side, up, fore, th, sh in ((0, "R", UAR, FAR, THR, SHR), (1, "L", UAL, FAL, THL, SHL)):
        l = limbs[s]; wrist, grip, ankle = Vector(l["wrist"]), Vector(l["grip"]), Vector(l["ankle"]); out = 1 if s else -1
        bone(f"upper arm.{side}", joint(up), joint(fore), "CHEST", up=(1, 0, 0))
        bone(f"forearm.{side}", joint(fore), wrist, f"upper arm.{side}", up=(1, 0, 0)).use_connect = True
        bone(f"hand.{side}", wrist, grip, f"forearm.{side}", up=(1, 0, 0))
        bone(f"thigh.{side}", joint(th), joint(sh), "HIPS", up=(1, 0, 0))
        bone(f"shin.{side}", joint(sh), ankle, f"thigh.{side}", up=(1, 0, 0)).use_connect = True
        bone(f"foot.{side}", ankle, ankle + Vector((0.2, 0, -0.05)), up=(0, 0, 1))
        # (Which way his elbow and his knee bend: the game's own.)
        arms[side] = (up, fore, th, sh)
        hinder = s == 0
        for name, at, way, parent in ((f"elbow.{side}", joint(up), (-0.45, out * (0.9 if hinder else 0.7), -0.55), "CHEST"), (f"knee.{side}", joint(th), (1, out * 0.28, 0), "HIPS")):
            # (That way from his shoulder or his hip, however he turns: a bone laid that far from nothing, and put on the joint.)
            p = Vector(way).normalized() * 1.5
            bone(name, p, p + Vector((0, 0, 0.08)), None, False)
            bone("at " + name, at, at + Vector((0, 0, 0.08)), parent, False)
    long = (Vector(frames[0]["butt"]) - Vector(frames[0]["edge"])).length
    e, b0, f0 = (Vector(frames[0][k]) for k in ("edge", "butt", "face"))
    rest = spade_matrix(e, b0, f0)
    sp = bone("SPADE", (0, 0, 0), (0, 0.4, 0), deform=False); sp.matrix = rest
    # Each hand's place on the shaft: a bone of the spade's, laid as his hand is modelled, so that it takes his hand's turn.
    for name, side in (("FRONT HAND", "L"), ("back hand", "R")):
        k = root[FAL if side == "L" else FAR] + 1
        hb = arm.edit_bones[f"hand.{side}"]
        t = bone(name, (0, 0, 0), (0, 0.1, 0), "SPADE", False)
        t.length = 0.1; t.matrix = first[k] @ hb.matrix
    names = {b.name: b.matrix.copy() for b in arm.edit_bones}
    x_of = {b.name: (b.x_axis.copy(), b.head.copy(), b.tail.copy()) for b in arm.edit_bones}
    bpy.ops.object.mode_set(mode="OBJECT")

    # The skin: each of the game's bones by the control that moves it, his fingers closed first as they are on the shaft.
    mover = []
    for k, (part, r, *_ , above) in enumerate(cuts):
        side = "L" if part in (UAL, FAL, THL, SHL) else "R"
        if part == HEAD: mover.append({"head": 1})
        elif part in (UAL, UAR): mover.append({f"upper arm.{side}": 1})
        elif part in (FAL, FAR): mover.append({f"forearm.{side}" if k == r else f"hand.{side}": 1})
        elif part in (THL, THR): mover.append({f"thigh.{side}": 1})
        elif part in (SHL, SHR): mover.append({f"shin.{side}" if k == r else f"foot.{side}": 1})
        elif part == TRUNK: w = round(max(above, 0.18), 2); mover.append({"CHEST" if w >= 1 else f"back {w}": 1})
        else: mover.append({})
    bend = [Matrix.Identity(4) for _ in cuts]
    for part, l in ((FAR, limbs[0]), (FAL, limbs[1])):
        hand = root[part] + 1
        for k in range(hand + 1, l["to"] + 1): bend[k] = first[hand].inverted() @ first[k]
    verts, groups = [], []
    for v in d["v"]:
        p, g, q = Vector(v[:3]), {}, Vector((0, 0, 0)); total = sum(v[9:13]) or 1
        for b, w in zip(v[5:9], v[9:13]):
            if not w: continue
            q += (bend[b] @ p) * (w / total)
            for n, share in mover[b].items(): g[n] = g.get(n, 0) + share * w / total
        verts.append(q), groups.append(g)
    tris = [d["t"][i:i + 3] for i in range(0, len(d["t"]), 3)]
    held = {k for k, c in enumerate(cuts) if c[0] in (WEAPON, SHIELD)}
    tris = [t for t in tris if not all(d["v"][i][5] in held for i in t)]  # (his own arms are laid by)
    me = bpy.data.meshes.new(kind); me.from_pydata(verts, [], tris); me.update()
    uv = me.uv_layers.new(name="uv")
    for loop in me.loops: v = d["v"][loop.vertex_index]; uv.data[loop.index].uv = (v[3] / 65535, 1 - v[4] / 65535)
    me.materials.append(material("soldier", image=f"{ROOT}/game/web/models/{kind}.webp"))
    for p in me.polygons: p.use_smooth = True
    body = bpy.data.objects.new("soldier (follows)", me); sc.collection.objects.link(body)
    for n in {n for g in groups for n in g}: body.vertex_groups.new(name=n)
    for i, g in enumerate(groups):
        for n, w in g.items(): body.vertex_groups[n].add([i], w, "REPLACE")
    body.modifiers.new("rig", "ARMATURE").object = rig
    body.parent = rig; body.hide_select = True
    tool = bpy.data.objects.new("spade (follows)", spade_mesh(long)); sc.collection.objects.link(tool)
    tool.parent, tool.parent_type, tool.parent_bone, tool.hide_select = rig, "BONE", "SPADE", True
    tool.matrix_parent_inverse = Matrix.Translation((0, -0.4, 0))

    # Arms to the shaft, legs to the feet.
    pb, bends = rig.pose.bones, []
    for side in "RL":
        target = "FRONT HAND" if side == "L" else "back hand"
        for lower, upper, goal, pole in ((f"forearm.{side}", f"upper arm.{side}", target, f"elbow.{side}"), (f"shin.{side}", f"thigh.{side}", f"foot.{side}", f"knee.{side}")):
            c = pb[lower].constraints.new("IK")
            c.target, c.subtarget, c.pole_target, c.pole_subtarget, c.chain_count, c.use_stretch = rig, goal, rig, pole, 2, False
            bends.append((c, lower))
            c = pb[pole].constraints.new("COPY_LOCATION"); c.target, c.subtarget, c.use_offset = rig, "at " + pole, True
        c = pb[f"hand.{side}"].constraints.new("COPY_ROTATION"); c.target, c.subtarget = rig, target

    for w in shares:
        c = pb[f"back {w}"].constraints.new("COPY_ROTATION"); c.target, c.subtarget, c.influence, c.target_space, c.owner_space = rig, "CHEST", w, "LOCAL", "LOCAL"

    # The keys: at every moment of the stroke, and the first again at the end, so that it goes round.
    act = {"HIPS": 1, "CHEST": 7, "head": root[HEAD], "SPADE": None, "FRONT HAND": root[FAL] + 1, "back hand": root[FAR] + 1}
    for n, _ in rows + [([1.0] + rows[0][0][1:], "")]:
        f = round(n[0] * 100); fr = frames[f]
        sc.frame_set(f)
        want = {}
        for name, k in act.items():
            if name == "SPADE": want[name] = spade_matrix(*(Vector(fr[q]) for q in ("edge", "butt", "face")))
            elif "hand" in name.lower(): want[name] = game_matrix(fr, k) @ names["hand.L" if name[0] == "F" else "hand.R"]
            elif name == "HIPS": want[name] = Matrix.Translation(game_matrix(fr, root[THL]) @ joint(THL) - joint(THL)) @ names[name]
            else: want[name] = game_matrix(fr, k) @ names[name]
        for side, s in (("L", 1), ("R", 0)): want[f"foot.{side}"] = game_matrix(fr, root[SHL if s else SHR] + 1) @ names[f"foot.{side}"]
        for name in ("HIPS", "CHEST", "head", "SPADE", "FRONT HAND", "back hand", "foot.L", "foot.R"):
            p = pb[name]; p.rotation_mode = "QUATERNION"
            parent = arm.bones[name].parent
            local = (want[parent.name] @ names[parent.name].inverted() @ names[name]).inverted() @ want[name] if parent else names[name].inverted() @ want[name]
            loc, rot, _ = local.decompose()
            old = p.rotation_quaternion.copy()
            if old.dot(rot) < 0: rot.negate()
            p.location, p.rotation_quaternion, p.scale = loc, rot, (1, 1, 1)
            if name.startswith("foot") and f: continue
            p.keyframe_insert("location", frame=f, group=name), p.keyframe_insert("rotation_quaternion", frame=f, group=name)
    rig.animation_data.action.name = "digging"
    fine = {"HIPS": "sinks and shifts his weight: drag it (G)", "CHEST": "bends and turns his back: rotate it (R)", "SPADE": "where the blade is, and its angle: drag (G), rotate (R)",
            "FRONT HAND": "slides along the shaft: drag it"}
    for n, _ in rows: pass
    said = {0: "poised", 10: "drawn up", 22: "driven in", 30: "leant on", 42: "borne down", 54: "lifted", 64: "swung", 70: "THROWN", 77: "spilt", 89: "and back"}
    for n, note in rows: sc.timeline_markers.new(said.get(round(n[0] * 100), note or "key"), frame=round(n[0] * 100))

    # (Where his forward hand is asked to be, and where it is: he slides it up the shaft as far as he must to reach.)
    sc["asked"] = json.dumps({round(n[0] * 100): n[7] for n, _ in rows})

    # What may be moved is bright and in front; what follows is put away.
    show, away = arm.collections.new("MOVE THESE"), arm.collections.new("follows by itself")
    for b in arm.bones: (show if b.name in CONTROLS else away).assign(b)
    away.is_visible = False
    shapes = bpy.data.collections.new("handles"); sc.collection.children.link(shapes)
    def ring(name, r, square=False):
        n = 4 if square else 32; m = bpy.data.meshes.new(name)
        pts = [(r * math.cos((i + 0.5 * square) * 2 * math.pi / n), 0, r * math.sin((i + 0.5 * square) * 2 * math.pi / n)) for i in range(n)]
        m.from_pydata(pts, [(i, (i + 1) % n) for i in range(n)], []); ob = bpy.data.objects.new(name, m); shapes.objects.link(ob); return ob
    look = {"HIPS": (ring("handle hips", 0.42, True), 1, (1, 0.75, 0.1)), "CHEST": (ring("handle chest", 0.36), 1, (0.2, 0.8, 1)), "SPADE": (ring("handle spade", 0.2), 1, (1, 0.25, 0.2)),
            "FRONT HAND": (ring("handle hand", 0.12), 1, (0.3, 1, 0.35))}
    for name, (ob, size, colour) in look.items():
        p = pb[name]; p.custom_shape, p.use_custom_shape_bone_size, p.custom_shape_wire_width = ob, False, 4
        p.custom_shape_translation = (0, {"HIPS": 0, "CHEST": 0.45, "SPADE": 0.16, "FRONT HAND": 0.05}[name], 0)
        p.color.palette = "CUSTOM"; p.color.custom.normal, p.color.custom.select, p.color.custom.active = colour, (1, 1, 1), (1, 1, 1)
        p.lock_scale = (True,) * 3
        if name == "CHEST": p.lock_location = (True,) * 3
        if name == "HIPS": p.lock_rotation = (True,) * 3; p.lock_rotation_w = True
    shapes.hide_viewport = shapes.hide_render = True
    rig.show_in_front = True

    # The ground, with the hole he digs marked; light; a camera to the side.
    g = bpy.data.meshes.new("ground"); g.from_pydata([(-2, -2.5, 0), (2.6, -2.5, 0), (2.6, 2.5, 0), (-2, 2.5, 0)], [], [(0, 1, 2, 3)]); g.materials.append(material("earth", (0.20, 0.15, 0.09)))
    go = bpy.data.objects.new("ground", g); sc.collection.objects.link(go); go.hide_select = True
    w = bpy.data.worlds.new("sky"); sc.world = w; w.use_nodes = True; w.node_tree.nodes["Background"].inputs[0].default_value = (0.35, 0.38, 0.42, 1)
    sun = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN")); sun.data.energy = 3; sun.rotation_euler = (0.7, 0.3, 0.5); sc.collection.objects.link(sun); sun.hide_select = True
    cd = bpy.data.cameras.new("view"); cd.lens = 45; cam = bpy.data.objects.new("view", cd); sc.collection.objects.link(cam); sc.camera = cam; cam.hide_select = True
    cam.location = (3.4, -4.2, 1.9); cam.rotation_euler = (Vector((0.35, 0.1, 0.85)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    note = bpy.data.texts.new("READ ME"); note.write("Move only these:\n" + "\n".join(f"  {n}: {t}" for n, t in fine.items()) + "\n\nSave, and Claude takes it into the game: tools/dig/dig.py take\n")
    bpy.context.view_layer.objects.active = rig
    sc.frame_set(0)

    # Which way round Blender counts a bend is found by trying: the one that puts the joint where the game has it.
    for c, lower in bends:
        side, k = lower[-1], root[{"forearm.R": FAR, "forearm.L": FAL, "shin.R": SHR, "shin.L": SHL}[lower]]
        def off(angle):
            c.pole_angle = angle; e = 0
            for f in (0, 42, 70):
                sc.frame_set(f); e += (pb[lower].head - game_matrix(frames[f], k) @ Vector(cuts[k][2:5])).length
            return e
        best = min((math.radians(a) for a in range(-180, 180, 15)), key=off)
        for step in (5, 1): best = min((best + math.radians(step * i) for i in range(-3, 4)), key=off)
        c.pole_angle = best

    # How near his skin is to the game's, at every key.
    worst = joints = 0
    for n, _ in rows:
        f = round(n[0] * 100); sc.frame_set(f); dg = bpy.context.evaluated_depsgraph_get(); ev = body.evaluated_get(dg).data
        mats = [game_matrix(frames[f], k) for k in range(d["bones"])]
        far, where = 0, 0
        for i, v in enumerate(d["v"]):
            if v[5] in held: continue
            t = sum(v[9:13]) or 1; q = Vector((0, 0, 0))
            for b, wt in zip(v[5:9], v[9:13]):
                if wt: q += (mats[b] @ Vector(v[:3])) * (wt / t)
            e = (rig.matrix_world @ ev.vertices[i].co - q).length
            if e > far: far, where = e, i
        print(f"frame {f:3d}: furthest from the game's own {far * 100:.1f} cm, by {list(groups[where])}")
        worst = max(worst, far)
        for n, k in ((f"{b}.{q}", root[p]) for q, ps in (("R", (FAR, SHR)), ("L", (FAL, SHL))) for b, p in zip(("forearm", "shin"), ps)):
            joints = max(joints, (pb[n].head - mats[k] @ Vector(cuts[k][2:5])).length)
        for q, l, p in (("R", limbs[0], FAR), ("L", limbs[1], FAL)): joints = max(joints, (pb[f"hand.{q}"].head - mats[root[p] + 1] @ Vector(l["wrist"])).length)
    sc["built"] = json.dumps({round(n[0] * 100): low_of(sc, pb, h, round(n[0] * 100)) for n, _ in rows})
    sc.frame_set(0)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(path))
    if preview:
        sc.render.engine = "CYCLES"; sc.cycles.samples = 12; sc.cycles.use_denoising = False; sc.render.resolution_x = sc.render.resolution_y = 360
        for n, _ in rows: sc.frame_set(round(n[0] * 100)); sc.render.filepath = os.path.join(preview, f"{round(n[0] * 100):03d}.png"); bpy.ops.render.render(write_still=True)
    print(f"built {path}; skin at worst {worst * 100:.1f} cm off the game's, elbows, knees and wrists {joints * 100:.1f} cm")


def take(path, out=None):
    bpy.ops.wm.open_mainfile(filepath=os.path.abspath(path))
    sc = bpy.context.scene; rig = bpy.data.objects["SOLDIER RIG"]; pb = rig.pose.bones; b = rig.data.bones
    h = 0.5 * (b["upper arm.L"].head_local.z + b["upper arm.R"].head_local.z) / 1.5
    old, built, asked = strokes(), json.loads(sc["built"]), json.loads(sc["asked"])
    # Every frame that has a key on a control; the earth on the blade as it was at that moment.
    keys = set()
    action = rig.animation_data.action
    curves = [c for layer in action.layers for strip in layer.strips for bag in strip.channelbags for c in bag.fcurves]
    for c in curves:
        if any(f'["{n}"]' in c.data_path for n in CONTROLS): keys |= {round(k.co.x) for k in c.keyframe_points}
    load = lambda t: next((a[14] + (z[14] - a[14]) * (t - a[0]) / (z[0] - a[0]) for (a, _), (z, _) in zip(old, old[1:]) if a[0] <= t <= z[0]), 0)
    lines = []
    for f in sorted(k for k in keys if 0 <= k < 100):
        sc.frame_set(f); bpy.context.view_layer.update()
        s = pb["SPADE"].matrix; edge = s.translation / h; shaft = s.col[1].to_3d().normalized(); face = s.col[2].to_3d()
        low = low_of(sc, pb, h, f)
        if str(f) in built and abs(built[str(f)] - low) < 0.004: low = asked[str(f)]  # (not touched)
        level = shaft.cross(Vector((0, 0, 1))).normalized().cross(shaft)
        tilt = -math.degrees(math.atan2(level.cross(face).dot(shaft), level.dot(face)))
        turned = (pb["CHEST"].matrix @ b["CHEST"].matrix_local.inverted()).to_3x3()
        turn, lean = math.degrees(math.atan2(turned[1][0], turned[0][0])), math.degrees(math.atan2(-turned[2][0], turned[2][2]))
        turn = math.degrees(math.atan2(-turned[0][1], turned[1][1]))
        move = (pb["HIPS"].matrix.translation - b["HIPS"].head_local) / h
        note = next((t for n, t in old if round(n[0] * 100) == f), "")
        z = lambda v, p=2: f"{0.0 if abs(v) < 0.5 * 10 ** -p else v:.{p}f}f"
        t = f / 100
        lines.append(f"    {{{z(t)}, {{{{{z(edge.x, 3)}, {z(edge.y, 3)}, {z(edge.z, 3)}}}}}, {{{{{z(shaft.x, 3)}, {z(shaft.y, 3)}, {z(shaft.z, 3)}}}}}, {z(low, 3)}, {z(tilt, 1)}, {z(lean, 1)}, {z(turn, 1)}, "
                     f"{z(-move.z, 3)}, {z(move.x + 0.0022 * lean, 3)}, {z(move.y, 3)}, {z(load(t))}}}," + (f"  // {note}" if note else ""))
    text = open(TABLE).read()
    a, e = text.index("{\n") + 2, text.index("};")
    open(out or TABLE, "w").write(text[:a] + "\n".join(lines) + "\n" + text[e:])
    print(f"{len(lines)} moments written to {out or TABLE}")


if __name__ == "__main__":
    a = sys.argv[1:]
    opt = lambda k, d=None: a[a.index(k) + 1] if k in a else d
    if a[:1] == ["build"]: build(a[1], opt("--type", "heavy_infantry"), opt("--preview"))
    elif a[:1] == ["take"]: take(a[1], opt("--out"))
    else: print(__doc__)
