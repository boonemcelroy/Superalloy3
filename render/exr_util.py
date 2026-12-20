"""Read Blender OpenEXR renders as numpy arrays (linear RGB, top row first)."""
import numpy as np

def read_exr(path):
    import bpy
    img = bpy.data.images.load(path)
    w, h = img.size
    px = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(px)
    bpy.data.images.remove(img)
    return px.reshape(h, w, 4)[::-1, :, :3].copy()

def srgb_encode(x):
    x = np.clip(x, 0.0, None)
    return np.where(x <= 0.0031308, 12.92 * x, 1.055 * np.power(x, 1 / 2.4) - 0.055)

def to_png8(lin, path):
    import cv2
    s = np.clip(srgb_encode(lin), 0, 1)
    cv2.imwrite(path, (s[:, :, ::-1] * 255 + 0.5).astype(np.uint8))
