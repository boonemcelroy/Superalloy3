"""
Superalloy 3 — render/make_assets.py
Turns the four Cycles passes of hero_scene.py (linear OpenEXR, 2000 x 720) into
the editor's hero layers, and writes Source/HeroLayout.h.

  base = B                              sRGB JPEG, 4:4:4   (windings black)
  wind = max(W - B, 0)                  sRGB JPEG, 4:4:4   (what a winding of F0 = 1 adds,
                                                            its reflections and its bounce light)
  glow = (E + 0.6 * bloom(D)) / Gmax    PNG, code = 255 * n^(1/3), TPDF-dithered, cropped
                                        to the box where it can be seen

At run time, in linear light, per pixel:
  out = enc( dec(base) + F0(metal) * dec(wind) + k(T) * Gmax * (code/255)^3 )
with k(T) the blackbody colour and brightness of the winding (BlackbodyTable.h).
Each layer is written at 2x (2000 x 720) and 1x (1000 x 360, area-averaged in
linear light), so the editor composes at the screen's own pixel density.

Usage: bvenv/bin/python make_assets.py <passes-dir> <repo-dir> [debug-dir]
"""
import math
import os
import sys

import cv2
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from exr_util import read_exr, srgb_encode  # noqa: E402

PASSES, REPO = sys.argv[1], sys.argv[2]
DEBUG = sys.argv[3] if len(sys.argv) > 3 else None
OUT = os.path.join(REPO, "Resources", "Hero")
os.makedirs(OUT, exist_ok=True)

B = read_exr(os.path.join(PASSES, "hero_base.exr"))
Wt = read_exr(os.path.join(PASSES, "hero_white.exr"))
E = read_exr(os.path.join(PASSES, "hero_emit.exr"))
D = read_exr(os.path.join(PASSES, "hero_direct.exr"))
H2, W2 = B.shape[:2]
if (W2, H2) != (2000, 720):
    print(f"note: passes are {W2} x {H2}, not 2000 x 720 (a preview)")
for a in (Wt, E, D):
    assert a.shape == B.shape

rng = np.random.default_rng(20261218)


def bloom(img):
    """Glare of the camera around the glowing wire: three Gaussians at quarter size."""
    s = cv2.resize(img, (img.shape[1] // 4, img.shape[0] // 4), interpolation=cv2.INTER_AREA)
    acc = np.zeros_like(s)
    for sig, wgt in ((2, 0.5), (6, 0.3), (16, 0.2)):
        acc += wgt * cv2.GaussianBlur(s, (0, 0), sig)
    return cv2.resize(acc, (img.shape[1], img.shape[0]), interpolation=cv2.INTER_LINEAR)


def half(lin):
    return cv2.resize(lin, (lin.shape[1] // 2, lin.shape[0] // 2), interpolation=cv2.INTER_AREA)


def write_jpeg(lin, path):
    s = np.clip(srgb_encode(lin), 0.0, 1.0) * 255.0
    s = np.clip(np.floor(s + 0.5 + (rng.random(s.shape) - rng.random(s.shape)) * 0.5), 0, 255).astype(np.uint8)
    ok = cv2.imwrite(path, s[:, :, ::-1], [cv2.IMWRITE_JPEG_QUALITY, 95,
                                           cv2.IMWRITE_JPEG_SAMPLING_FACTOR, cv2.IMWRITE_JPEG_SAMPLING_FACTOR_444])
    assert ok, path


def glow_codes(n):
    """n in [0, 1] -> 8-bit code = 255 * n^(1/3), TPDF dither of one code."""
    c = np.cbrt(np.clip(n, 0.0, 1.0)) * 255.0
    d = rng.random(c.shape) - rng.random(c.shape)
    q = np.floor(c + 0.5 + d)
    q[n <= 0.0] = 0.0
    return np.clip(q, 0, 255).astype(np.uint8)


# ------------------------------------------------------------------ layers
base = np.clip(B, 0.0, None)
wind = np.clip(Wt - B, 0.0, None)
glow = np.clip(E, 0.0, None) + 0.6 * bloom(np.clip(D, 0.0, None))
gmax = float(np.percentile(glow, 99.995))            # a firefly may not set the scale
n2 = np.clip(glow / gmax, 0.0, 1.0)
n2[n2 < 2.0e-6] = 0.0                                # below 0.2 of a code at the hottest glow
n1 = np.clip(half(n2), 0.0, 1.0)
n1[n1 < 2.0e-6] = 0.0


def box_of(n, pad, align):
    ys, xs = np.nonzero(n.max(axis=2) > 0.0)
    x0, y0, x1, y1 = xs.min() - pad, ys.min() - pad, xs.max() + 1 + pad, ys.max() + 1 + pad
    x0, y0 = max(0, (x0 // align) * align), max(0, (y0 // align) * align)
    x1 = min(n.shape[1], -(-x1 // align) * align)
    y1 = min(n.shape[0], -(-y1 // align) * align)
    return int(x0), int(y0), int(x1 - x0), int(y1 - y0)


bx2 = box_of(n2, 2, 2)
bx1 = (bx2[0] // 2, bx2[1] // 2, bx2[2] // 2, bx2[3] // 2)

for tag, b, w, n, bx in (("2x", base, wind, n2, bx2), ("1x", half(base), half(wind), n1, bx1)):
    write_jpeg(b, os.path.join(OUT, f"hero_base_{tag}.jpg"))
    write_jpeg(w, os.path.join(OUT, f"hero_wind_{tag}.jpg"))
    x, y, ww, hh = bx
    g = glow_codes(n[y:y + hh, x:x + ww])
    ok = cv2.imwrite(os.path.join(OUT, f"hero_glow_{tag}.png"), g[:, :, ::-1], [cv2.IMWRITE_PNG_COMPRESSION, 9])
    assert ok

# ------------------------------------------------- camera, for the overlay
CAM = np.array([0.0, -0.84, 0.31])
TH = math.atan2(0.84, 0.24)
FWD = np.array([0.0, math.sin(TH), -math.cos(TH)])
UP = np.array([0.0, math.cos(TH), math.sin(TH)])
RIGHT = np.array([1.0, 0.0, 0.0])


def project(p, w=1000.0, h=360.0):
    d = np.asarray(p, dtype=float) - CAM
    z = d @ FWD
    px_per = 52.0 / 36.0 * w                          # lens / sensor width, horizontal fit
    return w / 2 + (d @ RIGHT) / z * px_per, h / 2 - (d @ UP) / z * px_per


POINTS = {
    "T1Coil": (-0.172, -0.040, 0.051),
    "T1Top": (-0.172, 0.0, 0.096),
    "T1Cap": (-0.138, 0.0, 0.144),
    "ToroidCentre": (0.0, 0.0, 0.078),
    "ToroidTop": (0.0, 0.0, 0.078 + 0.031 + 0.0105),
    "ToroidBottom": (0.0, -0.0105, 0.078 - 0.031 - 0.0105),
    "GateLeft": (-0.072, 0.0, 0.068),
    "GateRight": (0.072, 0.0, 0.068),
    "T2Coil": (0.172, -0.040, 0.051),
    "T2Top": (0.172, 0.0, 0.096),
    "T2Cap": (0.138, 0.0, 0.144),
    "StageFront": (0.0, -0.18, 0.0),
}
proj = {k: project(v) for k, v in POINTS.items()}

# -------------------------------------------------------------- header
lines = [
    "/*",
    "  Superalloy 3 — HeroLayout.h (generated by render/make_assets.py)",
    "  The hero render: sizes, where its glow can be seen, the glow layer's scale,",
    "  and points of the chain projected through the render camera (logical px).",
    "*/",
    "#pragma once",
    "",
    "namespace s3::hero",
    "{",
    "    inline constexpr int kLogicalW = 1000, kLogicalH = 360;",
    "    struct Box { int x, y, w, h; };",
    f"    inline constexpr Box kGlowBox2x {{ {bx2[0]}, {bx2[1]}, {bx2[2]}, {bx2[3]} }};",
    f"    inline constexpr Box kGlowBox1x {{ {bx1[0]}, {bx1[1]}, {bx1[2]}, {bx1[3]} }};",
    "    // linear radiance of glow code 255 for a winding emitting 1 W/sr/m^2 (Cycles units)",
    f"    inline constexpr float kGlowMax = {gmax:.6f}f;",
    "    struct Point { float x, y; };",
]
for k, (x, y) in proj.items():
    lines.append(f"    inline constexpr Point k{k} {{ {x:.1f}f, {y:.1f}f }};")
lines += ["}", ""]
with open(os.path.join(REPO, "Source", "HeroLayout.h"), "w", encoding="utf-8", newline="\n") as fh:
    fh.write("\n".join(lines))

cov2 = bx2[2] * bx2[3] / (W2 * H2)
print(f"gmax {gmax:.5f} (max {glow.max():.5f})  glow box 2x {bx2} ({cov2 * 100:.1f} % of the frame)  1x {bx1}")
for k, (x, y) in proj.items():
    print(f"  {k:13s} {x:7.1f} {y:7.1f}")
for f in sorted(os.listdir(OUT)):
    print(f"  {f:22s} {os.path.getsize(os.path.join(OUT, f)) / 1024:8.1f} KiB")

if DEBUG:
    os.makedirs(DEBUG, exist_ok=True)
    img = (np.clip(srgb_encode(half(base) + np.array([0.955, 0.638, 0.538]) * half(wind)), 0, 1) * 255).astype(np.uint8)[:, :, ::-1].copy()
    sc = img.shape[1] / 1000.0
    for k, (x, y) in proj.items():
        x, y = x * sc, y * sc
        cv2.circle(img, (int(round(x)), int(round(y))), 4, (0, 255, 255), 1, cv2.LINE_AA)
        cv2.putText(img, k, (int(x) + 6, int(y) - 4), cv2.FONT_HERSHEY_SIMPLEX, 0.32, (0, 255, 255), 1, cv2.LINE_AA)
    x, y, ww, hh = bx1
    cv2.rectangle(img, (x, y), (x + ww - 1, y + hh - 1), (255, 0, 255), 1)
    cv2.imwrite(os.path.join(DEBUG, "layout_check.png"), img)
