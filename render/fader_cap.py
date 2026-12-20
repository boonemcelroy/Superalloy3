"""
Superalloy 3 — fader cap (Blender 5.3, Cycles, CPU): a machined aluminium cap for a
horizontal fader, with a dished top, grip ridges on the faces you push, and a
cherry-red index line across the travel, painted onto the dish; seen slightly from
the front, on a transparent background (PNG, straight alpha).

Usage: bvenv/bin/python fader_cap.py <out.png> <width> <height> <samples>
"""
import bpy, math, sys
from mathutils import Vector

OUT, W, H, SPP = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene

def mat(name, color, metallic=0.0, rough=0.5, aniso=0.0, coat=0.0, emit=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1.0)
    p.inputs["Metallic"].default_value = metallic
    p.inputs["Roughness"].default_value = rough
    p.inputs["Anisotropic"].default_value = aniso
    p.inputs["Coat Weight"].default_value = coat
    if emit > 0:
        p.inputs["Emission Color"].default_value = (*color, 1.0)
        p.inputs["Emission Strength"].default_value = emit
    return m

ALU   = mat("alu", (0.78, 0.78, 0.79), metallic=1.0, rough=0.34, aniso=0.6)
DARK  = mat("dark", (0.03, 0.03, 0.032), metallic=1.0, rough=0.35)
INDEX = mat("index", (0.70, 0.035, 0.015), rough=0.25, coat=0.6, emit=0.18)

# body: rounded box, slightly tapered by a bevel; size in mm (scene units = mm/1000)
s = 0.001
bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0, 0, 8 * s))
body = bpy.context.object
body.scale = (14 * s, 24 * s, 16 * s)
bpy.ops.object.transform_apply(scale=True)
bv = body.modifiers.new("bevel", 'BEVEL'); bv.width = 2.2 * s; bv.segments = 6
body.data.materials.append(ALU)
bpy.ops.object.shade_smooth()

# dished top: a flattened sphere subtracted
bpy.ops.mesh.primitive_uv_sphere_add(radius=1.0, location=(0, 0, 16 * s + 60 * s - 1.4 * s), segments=256, ring_count=128)
dish = bpy.context.object
dish.scale = (60 * s, 60 * s, 60 * s)
bpy.ops.object.transform_apply(scale=True)
mod = body.modifiers.new("dish", 'BOOLEAN'); mod.operation = 'DIFFERENCE'; mod.object = dish; mod.solver = 'EXACT'
bpy.context.view_layer.objects.active = body
bpy.ops.object.modifier_apply(modifier="bevel")
bpy.ops.object.modifier_apply(modifier="dish")
bpy.data.objects.remove(dish, do_unlink=True)
body.select_set(True)
bpy.ops.object.shade_smooth_by_angle(angle=math.radians(35.0))   # the dish reads as one smooth surface

# grip ridges on the left and right faces (the ones you push along the travel)
for sx in (-1, 1):
    for k in range(6):
        z = (3.5 + k * 1.7) * s
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(sx * 7.05 * s, 0, z))
        r = bpy.context.object
        r.scale = (0.5 * s, 19.5 * s, 0.7 * s)
        r.data.materials.append(DARK)

# index line: across the travel (along the cap's length), painted onto the dished top
bpy.ops.mesh.primitive_plane_add(size=1.0, location=(0, 0, 30 * s))
ix = bpy.context.object
ix.scale = (1.3 * s, 21.0 * s, 1.0)
bpy.ops.object.transform_apply(scale=True)
bpy.ops.object.mode_set(mode='EDIT')
bpy.ops.mesh.subdivide(number_cuts=60)
bpy.ops.object.mode_set(mode='OBJECT')
sw = ix.modifiers.new("onto", 'SHRINKWRAP')
sw.target = body
sw.wrap_method = 'PROJECT'
sw.use_project_z = True
sw.use_negative_direction = True
sw.offset = 0.05 * s
ix.data.materials.append(INDEX)

# stem into the slot
bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0, 0, -2 * s))
st = bpy.context.object
st.scale = (3 * s, 8 * s, 4 * s)
st.data.materials.append(DARK)

def area(name, loc, target, size, energy, color=(1, 1, 1)):
    ld = bpy.data.lights.new(name, 'AREA'); ld.energy = energy; ld.size = size; ld.color = color
    o = bpy.data.objects.new(name, ld); bpy.context.collection.objects.link(o)
    o.location = loc
    o.rotation_mode = 'QUATERNION'
    o.rotation_quaternion = Vector((0, 0, -1)).rotation_difference((Vector(target) - Vector(loc)).normalized())

area("key", (-0.06, -0.08, 0.12), (0, 0, 0.008), 0.08, 0.28, (1.0, 0.97, 0.93))
area("fill", (0.08, -0.05, 0.05), (0, 0, 0.008), 0.08, 0.12, (0.88, 0.93, 1.0))
area("rim", (0.0, 0.10, 0.08), (0, 0, 0.008), 0.05, 0.35)

world = bpy.data.worlds.new("w"); scene.world = world; world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.02, 0.021, 0.024, 1.0)

cd = bpy.data.cameras.new("cam"); cd.lens = 85.0; cd.sensor_width = 36.0; cd.sensor_height = 36.0
cd.sensor_fit = 'VERTICAL'
cd.clip_start = 0.001                        # the camera sits 88 mm away: the default 100 mm would clip it all
cam = bpy.data.objects.new("cam", cd); bpy.context.collection.objects.link(cam)
target = Vector((0.0, 0.0, 0.008))
elev = math.radians(68.0)                    # looking mostly down, a little from the front
dist = 0.088
cam.location = target + Vector((0.0, -math.cos(elev), math.sin(elev))) * dist
cam.rotation_mode = 'XYZ'
cam.rotation_euler = (math.atan2(target.y - cam.location.y, cam.location.z - target.z), 0.0, 0.0)
scene.camera = cam

scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = SPP
scene.cycles.use_denoising = True
scene.render.threads_mode = 'FIXED'; scene.render.threads = 2
scene.render.resolution_x = W; scene.render.resolution_y = H
scene.render.film_transparent = True
scene.view_settings.view_transform = 'Standard'
scene.render.image_settings.file_format = 'PNG'
scene.render.image_settings.color_mode = 'RGBA'
scene.render.image_settings.color_depth = '8'
scene.render.filepath = OUT
bpy.ops.render.render(write_still=True)
print("rendered", OUT)
