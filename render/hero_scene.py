"""
Superalloy 3 — hero render (Blender 5.3, Cycles, CPU).

The full chain on a dark machined stage: T1 (step-up), the gated metal
(a toroidal winding between two 60 kV gate electrodes) and T2 (step-down).
Every winding is wound in the selected metal; the GUI tints and lights them.

Passes (all linear, OpenEXR):
  base   : the scene, windings as black metal (they reflect nothing)
  white  : the scene, windings as white metal (F0 = 1)
           -> the GUI adds tint(metal) * (white - base) to base
  emit   : lights off, windings emitting white light: their glow and its spill
  direct : lights off, everything else black: the glow as the camera sees it (bloom)

Usage:
  bvenv/bin/python hero_scene.py <outdir> <pass> <width> <height> <samples>
"""
import bpy, bmesh, math, sys
from mathutils import Vector

OUT, PASS, W, H, SPP = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5])

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'

# ----------------------------------------------------------------- materials
def mat(name, color, metallic=0.0, rough=0.5, aniso=0.0, coat=0.0, emit=None, spec=0.5):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1.0)
    p.inputs["Metallic"].default_value = metallic
    p.inputs["Roughness"].default_value = rough
    p.inputs["Anisotropic"].default_value = aniso
    p.inputs["Coat Weight"].default_value = coat
    p.inputs["Specular IOR Level"].default_value = spec
    if emit is not None:
        p.inputs["Emission Color"].default_value = (1.0, 1.0, 1.0, 1.0)
        p.inputs["Emission Strength"].default_value = emit
    return m

def lamination_material():
    m = mat("laminations", (0.105, 0.11, 0.118), metallic=0.85, rough=0.38)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    wave = nt.nodes.new("ShaderNodeTexWave")
    wave.wave_type = 'BANDS'
    wave.bands_direction = 'Y'
    wave.inputs["Scale"].default_value = 1400.0          # 0.35 mm laminations (object space)
    wave.inputs["Distortion"].default_value = 0.4
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.25
    bump.inputs["Distance"].default_value = 0.0002
    nt.links.new(tc.outputs["Object"], wave.inputs["Vector"])
    nt.links.new(wave.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], p.inputs["Normal"])
    return m

def brushed_stage_material():
    m = mat("stage", (0.055, 0.058, 0.064), metallic=1.0, rough=0.26, aniso=0.75)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 90.0
    noise.inputs["Detail"].default_value = 6.0
    mapping = nt.nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (1.0, 60.0, 1.0)   # streaks along x
    ramp = nt.nodes.new("ShaderNodeMapRange")
    ramp.inputs["To Min"].default_value = 0.18
    ramp.inputs["To Max"].default_value = 0.34
    nt.links.new(tc.outputs["Object"], mapping.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], noise.inputs["Vector"])
    nt.links.new(noise.outputs["Fac"], ramp.inputs["Value"])
    nt.links.new(ramp.outputs["Result"], p.inputs["Roughness"])
    return m

M_LAM   = lamination_material()
M_STAGE = brushed_stage_material()
M_BOB   = mat("bobbin", (0.30, 0.12, 0.035), rough=0.32, coat=0.4)        # amber phenolic
M_FRAME = mat("frame", (0.012, 0.012, 0.013), rough=0.42, coat=0.2)       # black powder coat
M_BOLT  = mat("bolt", (0.62, 0.62, 0.60), metallic=1.0, rough=0.22)
M_PORC  = mat("porcelain", (0.80, 0.79, 0.76), rough=0.07, coat=0.8)      # glazed porcelain
M_ROD   = mat("rod", (0.90, 0.89, 0.86), metallic=1.0, rough=0.08)        # polished nickel
M_ELEC  = mat("electrode", (0.93, 0.93, 0.92), metallic=1.0, rough=0.05)  # polished stainless
M_FORM  = mat("former", (0.18, 0.17, 0.16), rough=0.6)                    # toroid former
M_BLACK = mat("black", (0.0, 0.0, 0.0), rough=1.0, spec=0.0)

if PASS == "base":
    M_WIND = mat("winding", (0.0, 0.0, 0.0), metallic=1.0, rough=0.24)
elif PASS == "white":
    M_WIND = mat("winding", (1.0, 1.0, 1.0), metallic=1.0, rough=0.24)
else:
    M_WIND = mat("winding", (0.0, 0.0, 0.0), metallic=1.0, rough=0.24, emit=1.0)

def assign(obj, m):
    obj.data.materials.clear()
    obj.data.materials.append(m)
    return obj

# ------------------------------------------------------------------ geometry
def box(name, size, loc, m, bevel=0.0):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc)
    o = bpy.context.object
    o.name = name
    o.scale = size
    bpy.ops.object.transform_apply(scale=True)
    if bevel > 0:
        b = o.modifiers.new("bevel", 'BEVEL')
        b.width = bevel
        b.segments = 3
        b.limit_method = 'ANGLE'
    return assign(o, m)

def boolean_cut(target, cutter):
    mod = target.modifiers.new("cut", 'BOOLEAN')
    mod.operation = 'DIFFERENCE'
    mod.object = cutter
    mod.solver = 'EXACT'
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(cutter, do_unlink=True)

def cylinder(name, r, depth, loc, m, rot=(0, 0, 0), verts=48):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, location=loc, rotation=rot, vertices=verts)
    o = bpy.context.object
    o.name = name
    bpy.ops.object.shade_smooth()
    return assign(o, m)

def sphere(name, r, loc, m):
    bpy.ops.mesh.primitive_uv_sphere_add(radius=r, location=loc, segments=64, ring_count=32)
    o = bpy.context.object
    o.name = name
    bpy.ops.object.shade_smooth()
    return assign(o, m)

def lathe(name, profile, loc, m, segs=72):
    """Solid of revolution about z from (r, z) points (bottom to top)."""
    me = bpy.data.meshes.new(name)
    bm = bmesh.new()
    rings = []
    for (r, z) in profile:
        ring = []
        for k in range(segs):
            a = 2 * math.pi * k / segs
            ring.append(bm.verts.new((r * math.cos(a), r * math.sin(a), z)))
        rings.append(ring)
    for i in range(len(rings) - 1):
        for k in range(segs):
            bm.faces.new((rings[i][k], rings[i][(k + 1) % segs], rings[i + 1][(k + 1) % segs], rings[i + 1][k]))
    bm.faces.new(list(reversed(rings[0])))
    bm.faces.new(rings[-1])
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    o.location = loc
    for p in me.polygons:
        p.use_smooth = True
    return assign(o, m)

def rod(name, a, b, r, m):
    a, b = Vector(a), Vector(b)
    d = b - a
    o = cylinder(name, r, d.length, (a + b) / 2, m, verts=32)
    o.rotation_mode = 'QUATERNION'
    o.rotation_quaternion = Vector((0, 0, 1)).rotation_difference(d.normalized())
    return o

def wire(name, pts, r, m):
    cu = bpy.data.curves.new(name, 'CURVE')
    cu.dimensions = '3D'
    cu.bevel_depth = r
    cu.bevel_resolution = 3
    cu.use_fill_caps = True
    sp = cu.splines.new('POLY')
    sp.points.add(len(pts) - 1)
    for i, p in enumerate(pts):
        sp.points[i].co = (p[0], p[1], p[2], 1.0)
    o = bpy.data.objects.new(name, cu)
    bpy.context.collection.objects.link(o)
    cu.materials.append(m)
    return o

def rounded_rect_point(u, hx, hy, rc):
    """Point at fraction u (0..1) along a rounded rectangle (half extents hx, hy, corner rc)."""
    sx, sy = hx - rc, hy - rc
    segs = [2 * sx, 0.5 * math.pi * rc, 2 * sy, 0.5 * math.pi * rc, 2 * sx, 0.5 * math.pi * rc, 2 * sy, 0.5 * math.pi * rc]
    total = sum(segs)
    s = (u % 1.0) * total
    # start at the front-left straight (y = -hy), running +x
    k = 0
    while s > segs[k]:
        s -= segs[k]; k += 1
    if k == 0: return (-sx + s, -hy)
    if k == 1: a = -0.5 * math.pi + s / rc; return (sx + rc * math.cos(a), -sy + rc * math.sin(a))
    if k == 2: return (hx, -sy + s)
    if k == 3: a = s / rc; return (sx + rc * math.cos(a), sy + rc * math.sin(a))
    if k == 4: return (sx - s, hy)
    if k == 5: a = 0.5 * math.pi + s / rc; return (-sx + rc * math.cos(a), sy + rc * math.sin(a))
    if k == 6: return (-hx, sy - s)
    a = math.pi + s / rc
    return (-sx + rc * math.cos(a), -sy + rc * math.sin(a))

def coil(name, cx, hx, hy, rc, z0, z1, r_w, m):
    turns = int((z1 - z0) / (2.02 * r_w))
    pts = []
    per = 96
    for i in range(turns * per + 1):
        u = i / per
        x, y = rounded_rect_point(u, hx, hy, rc)
        pts.append((cx + x, y, z0 + r_w + u * 2.02 * r_w))
    return wire(name, pts, r_w, m)

# --------------------------------------------------------------- transformers
WINDINGS = []

def transformer(prefix, cx, mirror):
    W, H, D = 0.106, 0.090, 0.046        # core: width, height, stack depth
    leg, win_w = 0.0176, 0.0177
    cl = W - 2 * leg - 2 * win_w         # centre leg width
    zb = 0.006                           # core sits on the frame feet
    core = box(prefix + "core", (W, D, H), (cx, 0, zb + H / 2), M_LAM, bevel=0.0006)
    for sgn in (-1, 1):
        wx = cx + sgn * (cl / 2 + win_w / 2)
        cut = box(prefix + "win", (win_w, D * 2, H - 2 * leg), (wx, 0, zb + H / 2), M_LAM)
        boolean_cut(core, cut)
    # bobbin and coil around the centre leg, protruding front and back
    build = 0.0165
    hx0, hy0 = cl / 2 + 0.0015, D / 2 + 0.0015
    zc0, zc1 = zb + leg + 0.0012, zb + H - leg - 0.0012
    box(prefix + "flange_lo", (2 * (hx0 + build + 0.002), 2 * (hy0 + build + 0.002), 0.0016), (cx, 0, zc0 + 0.0008), M_BOB, bevel=0.0004)
    box(prefix + "flange_hi", (2 * (hx0 + build + 0.002), 2 * (hy0 + build + 0.002), 0.0016), (cx, 0, zc1 - 0.0008), M_BOB, bevel=0.0004)
    zdiv = zc0 + 0.42 * (zc1 - zc0)
    box(prefix + "flange_mid", (2 * (hx0 + build + 0.0015), 2 * (hy0 + build + 0.0015), 0.0012), (cx, 0, zdiv), M_BOB, bevel=0.0003)
    rc = build + 0.0025
    # primary (heavier wire) below, HV winding (fine wire) above
    WINDINGS.append(coil(prefix + "primary", cx, hx0 + build - 0.0007, hy0 + build - 0.0007, rc, zc0 + 0.0016, zdiv - 0.0006, 0.00072, M_WIND))
    WINDINGS.append(coil(prefix + "hv", cx, hx0 + build - 0.00045, hy0 + build - 0.00045, rc, zdiv + 0.0006, zc1 - 0.0016, 0.00045, M_WIND))
    # inner layers glimpsed through the windows (dark, slightly smaller)
    # clamp frame: angle brackets front and back on both yokes, feet, bolts
    for sy in (-1, 1):
        for zz in (zb + leg / 2, zb + H - leg / 2):
            box(prefix + "clamp", (W + 0.012, 0.0022, leg + 0.003), (cx, sy * (D / 2 + 0.0011), zz), M_FRAME, bevel=0.0005)
            for bx in (-1, 1):
                cylinder(prefix + "bolt", 0.0026, 0.004, (cx + bx * (W / 2 - 0.006), sy * (D / 2 + 0.0035), zz), M_BOLT,
                         rot=(math.pi / 2, 0, 0), verts=6)
    for bx in (-1, 1):
        box(prefix + "foot", (0.010, D + 0.026, 0.006), (cx + bx * (W / 2 - 0.002), 0, 0.003), M_FRAME, bevel=0.0008)
    # HV bushing on the top clamp, toward the centre
    bx = cx + (-mirror) * 0.0
    bxs = cx + mirror * 0.034
    top = zb + H + 0.0015
    prof = [(0.0085, 0.0), (0.0085, 0.004), (0.0065, 0.006)]
    z = 0.006
    for k in range(3):                       # sheds
        prof += [(0.0062, z), (0.0125, z + 0.002), (0.0122, z + 0.0035), (0.0062, z + 0.006)]
        z += 0.0085
    prof += [(0.0058, z + 0.002), (0.0045, z + 0.004)]
    lathe(prefix + "bushing", prof, (bxs, 0, top), M_PORC)
    cap_z = top + z + 0.004
    cylinder(prefix + "cap", 0.0052, 0.008, (bxs, 0, cap_z + 0.004), M_ROD, verts=48)
    sphere(prefix + "capball", 0.0062, (bxs, 0, cap_z + 0.011), M_ROD)
    return (bxs, 0.0, cap_z + 0.011)

T1_TERM = transformer("t1_", -0.172, +1)
T2_TERM = transformer("t2_", +0.172, -1)

# --------------------------------------------------------------- gated metal
TZ = 0.078                                   # toroid centre height
R, r = 0.031, 0.0105
bpy.ops.mesh.primitive_torus_add(major_radius=R, minor_radius=r, location=(0, 0, TZ),
                                 rotation=(math.pi / 2, 0, 0), major_segments=96, minor_segments=32)
former = bpy.context.object
bpy.ops.object.shade_smooth()
assign(former, M_FORM)

def toroid_winding(turns, rw, gap):
    pts = []
    per = 28
    th0, th1 = 0.5 * math.pi + gap / 2, 0.5 * math.pi + 2 * math.pi - gap / 2
    n = turns * per
    for i in range(n + 1):
        th = th0 + (th1 - th0) * i / n
        ph = 2 * math.pi * turns * i / n
        rr = r + rw
        x = (R + rr * math.cos(ph)) * math.cos(th)
        z = (R + rr * math.cos(ph)) * math.sin(th)
        y = rr * math.sin(ph)
        pts.append((x, y, TZ + z))
    return pts

tw = 0.00082
WINDINGS.append(wire("toroid_winding", toroid_winding(84, tw, 0.42), tw, M_WIND))
# leads from the two winding ends, up to the terminals
lead_l = Vector(((R + r) * math.cos(0.5 * math.pi + 0.21), 0, TZ + (R + r) * math.sin(0.5 * math.pi + 0.21)))
lead_r = Vector(((R + r) * math.cos(0.5 * math.pi - 0.21), 0, TZ + (R + r) * math.sin(0.5 * math.pi - 0.21)))
term_l = Vector((-0.016, 0, TZ + R + r + 0.016))
term_r = Vector((+0.016, 0, TZ + R + r + 0.016))
WINDINGS.append(wire("lead_l", [lead_l, (lead_l + term_l) / 2 + Vector((0, 0, 0.002)), term_l], tw, M_WIND))
WINDINGS.append(wire("lead_r", [lead_r, (lead_r + term_r) / 2 + Vector((0, 0, 0.002)), term_r], tw, M_WIND))
for t in (term_l, term_r):
    sphere("term", 0.0036, t, M_ROD)
# post and plinth
lathe("toroid_post", [(0.0095, 0.0), (0.0095, 0.003), (0.0055, 0.006), (0.0050, 0.020), (0.0085, 0.022),
                      (0.0080, 0.026), (0.0048, 0.028), (0.0046, TZ - R - r - 0.002), (0.0070, TZ - R - r + 0.001)],
      (0, 0, 0.0), M_PORC)
box("plinth", (0.11, 0.07, 0.006), (0, 0, 0.003), M_FRAME, bevel=0.0012)

# gate electrodes: polished spheres on porcelain columns either side
for sx in (-1, 1):
    ex = sx * 0.072
    prof = [(0.0095, 0.0), (0.0095, 0.004), (0.0060, 0.007)]
    z = 0.007
    for k in range(5):
        prof += [(0.0055, z), (0.0105, z + 0.0018), (0.0102, z + 0.0031), (0.0055, z + 0.0052)]
        z += 0.0078
    prof += [(0.0045, z + 0.004)]
    lathe("gate_col", prof, (ex, 0, 0.006), M_PORC)
    sphere("gate_ball", 0.0145, (ex, 0, 0.006 + z + 0.004 + 0.012), M_ELEC)
    box("gate_foot", (0.026, 0.026, 0.006), (ex, 0, 0.003), M_FRAME, bevel=0.0012)

# bus rods: level runs from the bushing caps, then down onto the toroid's terminals
for (tx, term) in ((T1_TERM, term_l), (T2_TERM, term_r)):
    corner = (term.x, 0.0, tx[2])
    rod("bus_run", tx, corner, 0.0021, M_ROD)
    rod("bus_drop", corner, (term.x, 0.0, term.z + 0.0030), 0.0021, M_ROD)
    sphere("bus_elbow", 0.0030, corner, M_ROD)

# -------------------------------------------------------------------- stage
stage = box("stage", (0.92, 0.36, 0.024), (0, 0.035, -0.012), M_STAGE, bevel=0.003)
back = box("backwall", (2.4, 0.02, 0.8), (0, 0.42, 0.3), mat("wall", (0.012, 0.012, 0.014), rough=0.8))

# ------------------------------------------------------------------ lighting
def area(name, loc, target, size, energy, color=(1, 1, 1), size_y=None):
    ld = bpy.data.lights.new(name, 'AREA')
    ld.energy = energy
    ld.color = color
    ld.shape = 'RECTANGLE'
    ld.size = size
    ld.size_y = size_y if size_y is not None else size
    o = bpy.data.objects.new(name, ld)
    bpy.context.collection.objects.link(o)
    o.location = loc
    d = Vector(target) - Vector(loc)
    o.rotation_mode = 'QUATERNION'
    o.rotation_quaternion = Vector((0, 0, -1)).rotation_difference(d.normalized())
    return o

lights_on = PASS in ("base", "white")
if lights_on:
    area("key", (-0.45, -0.55, 0.62), (-0.03, 0, 0.06), 0.55, 7.5, (1.0, 0.97, 0.93), 0.40)
    area("fill", (0.55, -0.50, 0.30), (0.05, 0, 0.06), 0.60, 1.2, (0.88, 0.93, 1.0))
    area("rim_l", (-0.40, 0.45, 0.32), (-0.12, 0, 0.08), 0.30, 4.0, (0.95, 0.97, 1.0), 0.06)
    area("rim_r", (0.40, 0.45, 0.32), (0.12, 0, 0.08), 0.30, 4.0, (0.95, 0.97, 1.0), 0.06)
    area("top", (0.0, 0.05, 0.75), (0.0, 0.0, 0.0), 0.9, 1.4, (1.0, 1.0, 1.0), 0.25)

world = bpy.data.worlds.new("world")
scene.world = world
world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.0012, 0.0013, 0.0016, 1.0) if lights_on else (0, 0, 0, 1)

# "direct": only the glowing windings, everything else absorbs
if PASS == "direct":
    for o in bpy.data.objects:
        if o.type in ('MESH', 'CURVE') and o not in WINDINGS:
            o.data.materials.clear()
            o.data.materials.append(M_BLACK)

# -------------------------------------------------------------------- camera
cam_d = bpy.data.cameras.new("cam")
cam_d.lens = 52.0
cam_d.sensor_width = 36.0
cam_d.dof.use_dof = True
cam_d.dof.aperture_fstop = 11.0
cam = bpy.data.objects.new("cam", cam_d)
bpy.context.collection.objects.link(cam)
target = Vector((0.0, 0.0, 0.070))
cam.location = Vector((0.0, -0.84, 0.31))
cam.rotation_mode = 'QUATERNION'
cam.rotation_quaternion = Vector((0, 0, -1)).rotation_difference((target - cam.location).normalized())
# keep the horizon level: rotate about the view axis so camera-x stays horizontal
cam.rotation_mode = 'XYZ'
cam.rotation_euler.y = 0.0
cam.rotation_euler.z = 0.0
cam.rotation_euler.x = math.atan2(math.hypot(target.y - cam.location.y, 0.0), cam.location.z - target.z)
cam_d.dof.focus_distance = (target - cam.location).length
scene.camera = cam

# -------------------------------------------------------------------- render
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = SPP
scene.cycles.use_adaptive_sampling = True
scene.cycles.adaptive_threshold = 0.006
scene.cycles.use_denoising = True
scene.cycles.denoiser = 'OPENIMAGEDENOISE'
scene.cycles.max_bounces = 8
scene.cycles.glossy_bounces = 6
scene.cycles.diffuse_bounces = 4
scene.cycles.transmission_bounces = 4
scene.cycles.caustics_reflective = False
scene.cycles.caustics_refractive = False
scene.cycles.sample_clamp_indirect = 8.0
scene.render.threads_mode = 'FIXED'
scene.render.threads = 2
scene.render.resolution_x = W
scene.render.resolution_y = H
scene.render.resolution_percentage = 100
scene.render.film_transparent = False
scene.view_settings.view_transform = 'Standard'
scene.view_settings.look = 'None'
scene.render.image_settings.file_format = 'OPEN_EXR'
scene.render.image_settings.color_depth = '32'
scene.render.filepath = f"{OUT}/hero_{PASS}.exr"
bpy.ops.render.render(write_still=True)
print("rendered", scene.render.filepath)
