"""
Superalloy 3 — render/panel_plate.py (Blender 5.3, Cycles, CPU)
The editor's faceplate, seen straight on (orthographic, 1 logical px = 1 mm):
graphite anodised aluminium, horizontally brushed, with diamond-cut chamfers on
every edge, silk-screened legends, socket-head screws, recessed beds and through
slots for the two faders, recessed glass windows for the displays, and pockets
for the header controls. The hero window (y 58-418) is left open: the editor
draws the transformer chain there.

The layout below is the single source of truth: this script also writes
Source/PanelLayout.h, which the editor uses for every control it places.

Usage: bvenv/bin/python panel_plate.py <repo-dir> <W> <H> <samples> [preview.png]
  W x H = 2000 x 1280 for the 2x plate; the 1x plate is area-averaged from it.
"""
import math
import os
import sys

import bpy
import bmesh
from mathutils import Vector

REPO, W, H, SPP = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
PREVIEW = sys.argv[5] if len(sys.argv) > 5 else None
FONT_DIR = os.path.join(REPO, "Resources", "Fonts")

# ------------------------------------------------------------------ layout (logical px)
CANVAS_W, CANVAS_H = 1000, 640
HERO_Y0, HERO_Y1 = 58, 418

METAL_POCKET = (232, 12, 380, 34)
EQ_POCKET = (628, 12, 168, 34)
BYPASS_POCKET = (812, 12, 162, 34)

DRIVE_SLIDER = (20, 452, 692, 60)
DRIVE_THUMB_R = 17
DRIVE_CAP = (34, 59)
DRIVE_PILL = (602, 427, 108, 22)
DRIVE_MIN, DRIVE_MAX = -24.0, 24.0

OUTPUT_SLIDER = (20, 570, 410, 44)
OUTPUT_THUMB_R = 14
OUTPUT_CAP = (28, 48)
OUTPUT_PILL = (322, 541, 108, 22)
OUTPUT_MIN, OUTPUT_MAX = -12.0, 18.0

GR_WINDOW = (740, 426, 234, 130)
SC_POCKET = (740, 572, 234, 40)
FOOTER_Y = 618


def travel(slider, r):
    x, y, w, h = slider
    return x + r, x + w - r, y + h / 2          # x at min, x at max, centre y


def value_x(slider, r, vmin, vmax, v):
    x0, x1, _ = travel(slider, r)
    return x0 + (v - vmin) / (vmax - vmin) * (x1 - x0)


DRIVE_X0, DRIVE_X1, DRIVE_CY = travel(DRIVE_SLIDER, DRIVE_THUMB_R)
OUT_X0, OUT_X1, OUT_CY = travel(OUTPUT_SLIDER, OUTPUT_THUMB_R)

# ------------------------------------------------------------------ scene
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
MM = 0.001


def X(px):
    return (px - CANVAS_W / 2) * MM


def Y(py):
    return (CANVAS_H / 2 - py) * MM


def principled(name, color, metallic=0.0, rough=0.5, coat=0.0, coat_rough=0.03, spec=0.5):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1.0)
    p.inputs["Metallic"].default_value = metallic
    p.inputs["Roughness"].default_value = rough
    p.inputs["Coat Weight"].default_value = coat
    p.inputs["Coat Roughness"].default_value = coat_rough
    p.inputs["Specular IOR Level"].default_value = spec
    return m, p


def brushed(m, p, strength):
    """Fine horizontal brushing: noise stretched along x, as a bump."""
    nt = m.node_tree
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (2.0, 900.0, 1.0)
    nz = nt.nodes.new("ShaderNodeTexNoise")
    nz.inputs["Scale"].default_value = 1.0
    nz.inputs["Detail"].default_value = 6.0
    nz.inputs["Roughness"].default_value = 0.62
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = 0.0004
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], nz.inputs["Vector"])
    nt.links.new(nz.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], p.inputs["Normal"])


M_PLATE, p = principled("anodised", (0.020, 0.021, 0.024), metallic=0.85, rough=0.36)
brushed(M_PLATE, p, 0.22)
M_CHAMFER, _ = principled("diamond_cut", (0.92, 0.92, 0.91), metallic=1.0, rough=0.14)
M_FLOOR, p = principled("pocket_floor", (0.012, 0.012, 0.014), metallic=0.7, rough=0.5)
brushed(M_FLOOR, p, 0.1)
M_GLASS, _ = principled("display_glass", (0.002, 0.002, 0.0025), rough=0.04, coat=1.0, coat_rough=0.015)
M_BLACK, _ = principled("void", (0.0, 0.0, 0.0), rough=1.0, spec=0.0)
M_SCREW, _ = principled("black_oxide", (0.05, 0.05, 0.055), metallic=1.0, rough=0.32)
M_PRINT, _ = principled("print_white", (0.80, 0.78, 0.74), rough=0.55)
M_PRINT_DIM, _ = principled("print_grey", (0.36, 0.35, 0.33), rough=0.6)
M_GREEN, _ = principled("print_green", (0.10, 0.42, 0.16), rough=0.55)
M_AMBER, _ = principled("print_amber", (0.80, 0.42, 0.06), rough=0.55)
M_RED, _ = principled("print_red", (0.78, 0.10, 0.03), rough=0.55)


def rrect_mesh(name, rect, r, z0, z1, segs=10):
    x, y, w, h = rect
    r = min(r, w / 2, h / 2)
    pts = []
    corners = ((x + w - r, y + r, -90.0), (x + w - r, y + h - r, 0.0), (x + r, y + h - r, 90.0), (x + r, y + r, 180.0))
    for cx, cy, a0 in corners:
        for k in range(segs + 1):
            a = math.radians(a0 + 90.0 * k / segs)
            pts.append((X(cx + r * math.cos(a)), Y(cy + r * math.sin(a))))
    pts.reverse()                                # counter-clockwise seen from +z: outward normals
    bm = bmesh.new()
    bot = [bm.verts.new((px, py, z0)) for px, py in pts]
    top = [bm.verts.new((px, py, z1)) for px, py in pts]
    bm.faces.new(bot[::-1])
    bm.faces.new(top)
    n = len(pts)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((bot[i], bot[j], top[j], top[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    return ob


def plate(name, y0, y1, cutters_coll):
    ob = rrect_mesh(name, (0, y0, CANVAS_W, y1 - y0), 0.01, -4.0 * MM, 0.0)
    ob.data.materials.append(M_PLATE)
    ob.data.materials.append(M_CHAMFER)
    if cutters_coll is not None:
        b = ob.modifiers.new("pockets", 'BOOLEAN')
        b.operation = 'DIFFERENCE'
        b.operand_type = 'COLLECTION'
        b.collection = cutters_coll
        b.solver = 'EXACT'
        b.material_mode = 'TRANSFER'             # pocket floors and walls take the cutters' material
    bv = ob.modifiers.new("chamfer", 'BEVEL')
    bv.width = 1.0 * MM
    bv.segments = 1
    bv.limit_method = 'ANGLE'
    bv.angle_limit = math.radians(40.0)
    bv.material = 1
    bv.harden_normals = False
    return ob


# ---- header plate
HEADER_CUT = bpy.data.collections.new("header_cut")
scene.collection.children.link(HEADER_CUT)
for nm, rect in (("metal", METAL_POCKET), ("eq", EQ_POCKET), ("bypass", BYPASS_POCKET)):
    ob = rrect_mesh("cut_" + nm, rect, 7, -1.2 * MM, 2.0 * MM)
    ob.data.materials.append(M_FLOOR)
    scene.collection.objects.unlink(ob)
    HEADER_CUT.objects.link(ob)
    ob.hide_render = True
plate("header", 0, HERO_Y0, HEADER_CUT)

# ---- lower plate
LOWER_CUT = bpy.data.collections.new("lower_cut")
scene.collection.children.link(LOWER_CUT)


def lower_cut(name, rect, r, depth, z_top=2.0):
    ob = rrect_mesh("cut_" + name, rect, r, -depth * MM, z_top * MM)
    ob.data.materials.append(M_FLOOR)
    scene.collection.objects.unlink(ob)
    LOWER_CUT.objects.link(ob)
    ob.hide_render = True


# fader beds (shallow) and slots (through)
DRIVE_BED = (DRIVE_X0 - DRIVE_CAP[0] / 2 - 3, DRIVE_CY - 16, (DRIVE_X1 - DRIVE_X0) + DRIVE_CAP[0] + 6, 32)
OUTPUT_BED = (OUT_X0 - OUTPUT_CAP[0] / 2 - 3, OUT_CY - 12, (OUT_X1 - OUT_X0) + OUTPUT_CAP[0] + 6, 24)
lower_cut("drive_bed", DRIVE_BED, 9, 0.8)
lower_cut("drive_slot", (DRIVE_X0 - 6, DRIVE_CY - 3, DRIVE_X1 - DRIVE_X0 + 12, 6), 3, 12.0)
lower_cut("output_bed", OUTPUT_BED, 7, 0.8)
lower_cut("output_slot", (OUT_X0 - 6, OUT_CY - 3, OUT_X1 - OUT_X0 + 12, 6), 3, 12.0)
for nm, rect, r in (("gr", GR_WINDOW, 6), ("drive_pill", DRIVE_PILL, 5), ("output_pill", OUTPUT_PILL, 5)):
    lower_cut(nm, rect, r, 2.0)
lower_cut("sc", SC_POCKET, 20, 1.2)
lower_cut("divider", (726, 426, 1.2, 186), 0.6, 0.5)          # machined groove: faders | meters
plate("lower", HERO_Y1, CANVAS_H, LOWER_CUT)

# glass in the display windows
for nm, rect, r in (("gr", GR_WINDOW, 6), ("drive_pill", DRIVE_PILL, 5), ("output_pill", OUTPUT_PILL, 5)):
    x, y, w, h = rect
    g = rrect_mesh("glass_" + nm, (x + 0.8, y + 0.8, w - 1.6, h - 1.6), max(1.0, r - 0.8), -1.6 * MM, -1.5 * MM)
    g.data.materials.append(M_GLASS)

# what is seen through the slots, and behind the hero window
back = rrect_mesh("backing", (-20, -20, CANVAS_W + 40, CANVAS_H + 40), 0.01, -9.0 * MM, -8.0 * MM)
back.data.materials.append(M_BLACK)

# ---- screws: socket-head cap screws, black oxide, hex socket
SCREWS = ((10, 29), (990, 29), (10, 429), (990, 429), (10, 630), (990, 630))
hex_cut = bpy.data.collections.new("hex")
scene.collection.children.link(hex_cut)
for i, (sx, sy) in enumerate(SCREWS):
    bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=3.3 * MM, depth=1.4 * MM, location=(X(sx), Y(sy), 0.3 * MM))
    head = bpy.context.object
    head.name = f"screw{i}"
    head.data.materials.append(M_SCREW)
    bv = head.modifiers.new("round", 'BEVEL')
    bv.width = 0.45 * MM
    bv.segments = 4
    bpy.ops.mesh.primitive_cylinder_add(vertices=6, radius=1.25 * MM, depth=3.0 * MM, location=(X(sx), Y(sy), 1.0 * MM))
    hx = bpy.context.object
    hx.rotation_euler.z = math.radians(30.0 + 13.0 * i)
    hx.hide_render = True
    b = head.modifiers.new("socket", 'BOOLEAN')
    b.operation = 'DIFFERENCE'
    b.object = hx
    b.solver = 'EXACT'
    head.modifiers.move(1, 0)

# ---- silk-screen legends
FONTS = {
    "semibold": bpy.data.fonts.load(os.path.join(FONT_DIR, "BarlowSemiCondensed-SemiBold.ttf")),
    "medium": bpy.data.fonts.load(os.path.join(FONT_DIR, "BarlowSemiCondensed-Medium.ttf")),
    "regular": bpy.data.fonts.load(os.path.join(FONT_DIR, "BarlowSemiCondensed-Regular.ttf")),
}
CAP = 0.7                                       # cap height / em


def legend(body, x, cy, size, align="LEFT", mat=None, font="medium", tracking=1.0):
    """Print `body` with its capitals centred on y = cy (logical px)."""
    cu = bpy.data.curves.new("txt", 'FONT')
    cu.body = body
    cu.font = FONTS[font]
    cu.size = size * MM
    cu.align_x = align
    cu.align_y = 'BOTTOM_BASELINE'
    cu.space_character = tracking
    ob = bpy.data.objects.new("legend_" + body[:12], cu)
    bpy.context.collection.objects.link(ob)
    ob.location = (X(x), Y(cy + CAP * size / 2), 0.03 * MM)
    ob.data.materials.append(mat or M_PRINT)
    return ob


def strip(x0, x1, cy, h, mat):
    ob = rrect_mesh("strip", (x0, cy - h / 2, x1 - x0, h), h / 2, 0.02 * MM, 0.03 * MM, segs=4)
    ob.data.materials.append(mat)


# header: wordmark and line
wm = legend("SUPERALLOY", 26, 23, 23, font="semibold", tracking=1.22)
bpy.context.view_layer.update()
WORDMARK_END = 26 + wm.dimensions.x / MM
legend("3", WORDMARK_END + 7, 23, 23, font="semibold", mat=M_RED)
legend("FLUX COMPRESSOR  \u00b7  60 kV", 27, 44, 10.5, font="medium", mat=M_PRINT_DIM, tracking=1.3)
print("wordmark ends at x", WORDMARK_END)

# drive
legend("DRIVE", 28, 438, 15, font="semibold", tracking=1.25)
for v in (-24, -18, -12, -6, 0, 6, 12, 18, 24):
    txt = "ONSET" if v == 0 else (("+" if v > 0 else "\u2212") + str(abs(v)))
    legend(txt, value_x(DRIVE_SLIDER, DRIVE_THUMB_R, DRIVE_MIN, DRIVE_MAX, v), 458.5, 9.5,
           align="CENTER", mat=M_PRINT_DIM if v != 0 else M_PRINT, tracking=1.1)
xg0 = value_x(DRIVE_SLIDER, DRIVE_THUMB_R, DRIVE_MIN, DRIVE_MAX, -24)
xv0 = value_x(DRIVE_SLIDER, DRIVE_THUMB_R, DRIVE_MIN, DRIVE_MAX, 0)
xw0 = value_x(DRIVE_SLIDER, DRIVE_THUMB_R, DRIVE_MIN, DRIVE_MAX, 12)
xw1 = value_x(DRIVE_SLIDER, DRIVE_THUMB_R, DRIVE_MIN, DRIVE_MAX, 24)
zy = DRIVE_BED[1] + DRIVE_BED[3] + 4.0
strip(xg0, xv0 - 1.5, zy, 2.0, M_GREEN)
strip(xv0 + 1.5, xw0 - 1.5, zy, 2.0, M_AMBER)
strip(xw0 + 1.5, xw1, zy, 2.0, M_RED)
legend("GREEN", (xg0 + xv0) / 2, 517, 10, align="CENTER", mat=M_GREEN, font="semibold", tracking=1.35)
legend("VERGE", (xv0 + xw0) / 2, 517, 10, align="CENTER", mat=M_AMBER, font="semibold", tracking=1.35)
legend("GLOW", (xw0 + xw1) / 2, 517, 10, align="CENTER", mat=M_RED, font="semibold", tracking=1.35)

# output
legend("OUTPUT", 28, 552, 15, font="semibold", tracking=1.25)
for v in (-12, -6, 0, 6, 12, 18):
    txt = "0" if v == 0 else (("+" if v > 0 else "\u2212") + str(abs(v)))
    legend(txt, value_x(OUTPUT_SLIDER, OUTPUT_THUMB_R, OUTPUT_MIN, OUTPUT_MAX, v), 571.5, 9.5,
           align="CENTER", mat=M_PRINT_DIM if v != 0 else M_PRINT, tracking=1.1)

# right column
legend("SIDECHAIN", SC_POCKET[0], SC_POCKET[1] - 9, 10.5, mat=M_PRINT_DIM, tracking=1.3)

# ---- light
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
    o.rotation_mode = 'QUATERNION'
    o.rotation_quaternion = Vector((0, 0, -1)).rotation_difference((Vector(target) - Vector(loc)).normalized())


area("sky", (0.0, 0.42, 1.25), (0.0, 0.0, 0.0), 1.8, 4.5, (1.0, 0.985, 0.96), 0.55)      # the brushed sheen
area("fill", (0.0, 0.9, 0.9), (0.0, 0.0, 0.0), 1.2, 15.0, (1.0, 0.98, 0.95), 0.6)        # the print, off the mirror
area("glint", (-0.85, 0.55, 0.32), (0.0, 0.0, 0.0), 0.25, 10.0, (1.0, 0.97, 0.92))       # chamfer highlights
area("kick", (0.9, -0.5, 0.25), (0.0, 0.0, 0.0), 0.3, 3.0, (0.85, 0.9, 1.0))

world = bpy.data.worlds.new("world")
scene.world = world
world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (0.15, 0.15, 0.16, 1.0)   # lights the chamfers all round

# ---- camera: orthographic, straight down, 1000 mm across
cd = bpy.data.cameras.new("cam")
cd.type = 'ORTHO'
cd.ortho_scale = CANVAS_W * MM
cam = bpy.data.objects.new("cam", cd)
bpy.context.collection.objects.link(cam)
cam.location = (0.0, 0.0, 1.0)
scene.camera = cam

scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = SPP
scene.cycles.adaptive_threshold = 0.008
scene.cycles.use_denoising = True
scene.cycles.blur_glossy = 0.5
scene.cycles.sample_clamp_indirect = 6.0
scene.render.threads_mode = 'FIXED'
scene.render.threads = 2
scene.render.resolution_x = W
scene.render.resolution_y = H
scene.render.resolution_percentage = 100
scene.view_settings.view_transform = 'Standard'
scene.view_settings.look = 'None'
scene.render.image_settings.file_format = 'OPEN_EXR'
scene.render.image_settings.color_depth = '32'
exr = os.path.join("/tmp", f"plate_{W}x{H}.exr")
scene.render.filepath = exr
bpy.ops.render.render(write_still=True)

# ---- JPEGs at 2x and 1x
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cv2  # noqa: E402
import numpy as np  # noqa: E402
from exr_util import read_exr, srgb_encode  # noqa: E402

lin = np.clip(read_exr(exr), 0.0, None)
rng = np.random.default_rng(640)


def enc8(x):
    s = np.clip(srgb_encode(x), 0, 1) * 255.0
    return np.clip(np.floor(s + 0.5 + (rng.random(s.shape) - rng.random(s.shape)) * 0.5), 0, 255).astype(np.uint8)[:, :, ::-1]


if PREVIEW:
    cv2.imwrite(PREVIEW, enc8(lin))
    print("preview", PREVIEW)
else:
    out = os.path.join(REPO, "Resources", "UI")
    os.makedirs(out, exist_ok=True)
    params = [cv2.IMWRITE_JPEG_QUALITY, 95, cv2.IMWRITE_JPEG_SAMPLING_FACTOR, cv2.IMWRITE_JPEG_SAMPLING_FACTOR_444]
    assert cv2.imwrite(os.path.join(out, "plate_2x.jpg"), enc8(lin), params)
    half = cv2.resize(lin, (W // 2, H // 2), interpolation=cv2.INTER_AREA)
    assert cv2.imwrite(os.path.join(out, "plate_1x.jpg"), enc8(half), params)
    print("plates written")

# ---- PanelLayout.h
def rect(r):
    return "{ " + ", ".join(str(int(round(v))) for v in r) + " }"


hdr = f"""/*
  Superalloy 3 — PanelLayout.h (generated by render/panel_plate.py)
  Where the rendered faceplate puts its pockets, beds, slots and windows, in
  logical px of the 1000 x 640 editor. The editor places every control from here.
*/
#pragma once

namespace s3::panel
{{
    struct Rect {{ int x, y, w, h; }};
    inline constexpr int kWidth = {CANVAS_W}, kHeight = {CANVAS_H}, kHeroY0 = {HERO_Y0}, kHeroY1 = {HERO_Y1};

    inline constexpr Rect kMetalPocket {rect(METAL_POCKET)};
    inline constexpr Rect kEqPocket {rect(EQ_POCKET)};
    inline constexpr Rect kBypassPocket {rect(BYPASS_POCKET)};

    inline constexpr Rect kDriveSlider {rect(DRIVE_SLIDER)};
    inline constexpr int kDriveThumbRadius = {DRIVE_THUMB_R}, kDriveCapW = {DRIVE_CAP[0]}, kDriveCapH = {DRIVE_CAP[1]};
    inline constexpr Rect kDrivePill {rect(DRIVE_PILL)};

    inline constexpr Rect kOutputSlider {rect(OUTPUT_SLIDER)};
    inline constexpr int kOutputThumbRadius = {OUTPUT_THUMB_R}, kOutputCapW = {OUTPUT_CAP[0]}, kOutputCapH = {OUTPUT_CAP[1]};
    inline constexpr Rect kOutputPill {rect(OUTPUT_PILL)};

    inline constexpr Rect kGrWindow {rect(GR_WINDOW)};
    inline constexpr Rect kScPocket {rect(SC_POCKET)};
    inline constexpr int kFooterY = {FOOTER_Y};
}}
"""
with open(os.path.join(REPO, "Source", "PanelLayout.h"), "w", encoding="utf-8", newline="\n") as fh:
    fh.write(hdr)
print("layout written")
