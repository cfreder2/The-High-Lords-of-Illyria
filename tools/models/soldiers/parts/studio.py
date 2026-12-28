"""The light and the camera a model is photographed in, for looking at it: five views 45 degrees apart from the front
round to the back, 30 degrees above the horizon, orthographic; a key light over the viewer's left shoulder, a soft
fill from the right and a rim light from behind, under a sky-to-earth world."""

import math

import bpy
from mathutils import Matrix, Vector

ELEVATION = 0.52
VIEWS = 5


def view(v):
    """The picture's right and up, and the direction toward the camera."""
    az = -v * math.pi / 4
    c = Vector((math.cos(az), math.sin(az), 0))
    toward = c * math.cos(ELEVATION) + Vector((0, 0, math.sin(ELEVATION)))
    right = (-toward).cross(Vector((0, 0, 1))).normalized()
    up = right.cross(-toward)
    return right, up, toward


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = 'CYCLES'
    c = s.cycles
    c.device = 'CPU'
    c.seed = 0
    c.use_animated_seed = False
    c.samples = 96
    c.use_adaptive_sampling = True
    c.adaptive_threshold = 0.02
    c.use_denoising = True
    c.denoiser = 'OPENIMAGEDENOISE'
    c.max_bounces = 4
    c.diffuse_bounces = 2
    c.glossy_bounces = 2
    c.transmission_bounces = 2
    c.transparent_max_bounces = 4
    c.sample_clamp_indirect = 4.0
    c.blur_glossy = 1.0
    c.caustics_reflective = False
    c.caustics_refractive = False
    s.render.film_transparent = True
    s.render.filter_size = 1.2
    s.render.threads_mode = 'AUTO'
    s.render.use_persistent_data = True
    s.view_settings.view_transform = 'Standard'
    s.view_settings.look = 'None'
    s.view_settings.exposure = 0.0
    s.view_settings.gamma = 1.0
    s.render.image_settings.file_format = 'PNG'
    s.render.image_settings.color_mode = 'RGBA'
    s.render.image_settings.color_depth = '8'
    s.render.resolution_percentage = 100
    s.render.use_border = True
    s.render.use_crop_to_border = False
    _world(s)
    return s


def _world(s):
    w = bpy.data.worlds.new('sky')
    s.world = w
    w.use_nodes = True
    nt = w.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputWorld')
    bg = nt.nodes.new('ShaderNodeBackground')
    tc = nt.nodes.new('ShaderNodeTexCoord')
    sep = nt.nodes.new('ShaderNodeSeparateXYZ')
    ramp = nt.nodes.new('ShaderNodeValToRGB')
    nt.links.new(tc.outputs['Generated'], sep.inputs['Vector'])
    nt.links.new(sep.outputs['Z'], ramp.inputs['Fac'])
    # Generated z runs -1..1 over the sphere: 0..1 here. Earth below, a pale sky above.
    mr = nt.nodes.new('ShaderNodeMapRange')
    mr.inputs['From Min'].default_value = -1.0
    mr.inputs['From Max'].default_value = 1.0
    nt.links.new(sep.outputs['Z'], mr.inputs['Value'])
    nt.links.new(mr.outputs['Result'], ramp.inputs['Fac'])
    els = ramp.color_ramp.elements
    els[0].position, els[0].color = 0.0, (0.12, 0.13, 0.09, 1)
    els[1].position, els[1].color = 1.0, (0.42, 0.5, 0.62, 1)
    e = els.new(0.47)
    e.color = (0.2, 0.2, 0.16, 1)
    e = els.new(0.53)
    e.color = (0.4, 0.42, 0.44, 1)
    nt.links.new(ramp.outputs['Color'], bg.inputs['Color'])
    bg.inputs['Strength'].default_value = 0.75
    nt.links.new(bg.outputs['Background'], out.inputs['Surface'])


class Studio:
    """A camera and three lights that turn with the view."""

    def __init__(self, scene):
        self.scene = scene
        cam = bpy.data.cameras.new('camera')
        cam.type = 'ORTHO'
        cam.clip_start, cam.clip_end = 0.1, 100
        self.cam = bpy.data.objects.new('camera', cam)
        scene.collection.objects.link(self.cam)
        scene.camera = self.cam
        self.lights = []
        for name, energy, angle in (('key', 3.4, 4.0), ('fill', 0.9, 30.0), ('rim', 2.6, 8.0)):
            l = bpy.data.lights.new(name, 'SUN')
            l.energy = energy
            l.angle = math.radians(angle)
            if name == 'fill':
                l.color = (0.85, 0.9, 1.0)
            if name == 'key':
                l.color = (1.0, 0.96, 0.9)
            ob = bpy.data.objects.new(name, l)
            scene.collection.objects.link(ob)
            self.lights.append(ob)

    def aim(self, v, centre_u, centre_v, scale):
        right, up, toward = view(v)
        m = Matrix((right, up, toward)).transposed()  # columns: the camera's x, y, z
        self.cam.matrix_world = Matrix.Translation(right * centre_u + up * centre_v + toward * 30.0) @ m.to_4x4()
        self.cam.data.ortho_scale = scale
        key = (toward * 0.7 + up * 0.5 - right * 0.5).normalized()
        fill = (toward * 0.8 + right * 0.6 - up * 0.1).normalized()
        rim = (-toward * 0.8 + up * 0.5 + right * 0.35).normalized()
        for ob, d in zip(self.lights, (key, fill, rim)):
            # A sun shines down its -z: point -z away from d.
            ob.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
