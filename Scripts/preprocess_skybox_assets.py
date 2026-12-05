r"""
Offline skybox & skyline silhouette preprocessor (preprocess_skybox_assets.py)

Reads raw images from D:\UE5\GAS\rawAssets\ambience\skybox\ without modifying them,
outputs clean Power-of-Two PNG textures into _processed\ and generates a visual QA
composite preview image.
"""

import os
import numpy as np
from PIL import Image

RAW_DIR = r"D:\UE5\GAS\rawAssets\ambience\skybox"
OUT_DIR = os.path.join(RAW_DIR, "_processed")
PREVIEW_PATH = (
    r"C:\Users\gemini-shadow\.gemini\antigravity\brain"
    r"\a57dced7-c2a5-4fbb-8146-c998e072cf46\scratch\skybox_composite_preview.png"
)
NIGHTCITY_PREVIEW_PATH = (
    r"C:\Users\gemini-shadow\.gemini\antigravity\brain"
    r"\a57dced7-c2a5-4fbb-8146-c998e072cf46\scratch\skybox_nightcity_preview.png"
)
PANO360_PREVIEW_PATH = (
    r"C:\Users\gemini-shadow\.gemini\antigravity\brain"
    r"\a57dced7-c2a5-4fbb-8146-c998e072cf46\scratch\skybox_pano360_preview.png"
)


def _smoothstep(edge0, edge1, x):
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _circular_lr_blend(arr, half_band=4):
    """Apply a gentle circular horizontal wrap blend across the left/right seam."""
    out = arr.copy()
    w = out.shape[1]
    for offset in range(half_band):
        # Distance across seam: pixel `offset` from left and `offset+1` from right
        # Blend factor approaches 0.5 right at the border and tapers to 0 at half_band
        t = 0.5 * (1.0 - (offset + 0.5) / float(half_band))
        left_col = arr[:, offset].copy()
        right_col = arr[:, w - 1 - offset].copy()
        out[:, offset] = left_col * (1.0 - t) + right_col * t
        out[:, w - 1 - offset] = right_col * (1.0 - t) + left_col * t
    return out


def _circular_tb_blend(arr, half_band=24):
    """Apply a gentle circular vertical wrap blend across the top/bottom seam."""
    out = arr.copy()
    h = out.shape[0]
    for offset in range(half_band):
        t = 0.5 * (1.0 - (offset + 0.5) / float(half_band))
        top_row = arr[offset, :].copy()
        bot_row = arr[h - 1 - offset, :].copy()
        out[offset, :] = top_row * (1.0 - t) + bot_row * t
        out[h - 1 - offset, :] = bot_row * (1.0 - t) + top_row * t
    return out


def _seam_mae(arr):
    rgb = arr[:, :, :3]
    return float(np.mean(np.abs(rgb[:, 0] - rgb[:, -1])))


def _tb_seam_mae(arr):
    rgb = arr[:, :, :3]
    return float(np.mean(np.abs(rgb[0, :] - rgb[-1, :])))


def process_skydome():
    src_path = os.path.join(RAW_DIR, "Code_Generated_Image.png")
    im = Image.open(src_path).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)
    h, w = arr.shape[:2]
    if (w, h) != (4096, 2048):
        im = im.resize((4096, 2048), Image.Resampling.LANCZOS)
        arr = np.asarray(im, dtype=np.float32)

    before_mae = _seam_mae(arr)
    arr = _circular_lr_blend(arr, half_band=4)
    after_mae = _seam_mae(arr)

    out_path = os.path.join(OUT_DIR, "T_SkyDome_StormNight_4K.png")
    Image.fromarray(np.clip(np.round(arr), 0, 255).astype(np.uint8), mode="RGB").save(
        out_path, format="PNG"
    )
    print(
        f"[SkyDome] {w}x{h} -> 4096x2048 RGB | LR seam MAE: {before_mae:.2f} -> {after_mae:.2f} | {out_path}"
    )
    return out_path, arr


def _extract_silhouette_rgba(rgb_arr, lum_low, lum_high, fill_rgb, top_fade=False):
    lum = np.max(rgb_arr, axis=2)
    alpha = _smoothstep(lum_low, lum_high, lum)

    if top_fade:
        h = rgb_arr.shape[0]
        y_norm = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None]
        v_fade = _smoothstep(0.10, 0.30, y_norm)
        alpha = alpha * v_fade

    out_rgb = rgb_arr.copy()

    # Lift semi-transparent edge pixels to avoid dark black fringes against bright clouds
    edge_mask = (alpha > 0.02) & (alpha < 0.95)
    denom = np.maximum(alpha[:, :, None], 0.35)
    lifted = np.clip(out_rgb / denom, 0.0, 255.0)
    out_rgb = np.where(edge_mask[:, :, None], lifted, out_rgb)

    # Fill fully transparent sky pixels with clean dark slate RGB for clean bilinear filtering
    bg_mask = alpha <= 0.01
    fill_arr = np.array(fill_rgb, dtype=np.float32)[None, None, :]
    out_rgb = np.where(bg_mask[:, :, None], fill_arr, out_rgb)

    rgba = np.concatenate([out_rgb, (alpha * 255.0)[:, :, None]], axis=2)
    return rgba


def process_silhouette():
    src_path = os.path.join(RAW_DIR, "剪影_2K.jpg")
    im = Image.open(src_path).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)

    # Crop top 160 pure-black rows -> 2752x1376 (exact 2.000:1 aspect ratio)
    arr = arr[160:, :, :]
    rgba = _extract_silhouette_rgba(
        arr, lum_low=4.0, lum_high=20.0, fill_rgb=(18.0, 28.0, 42.0), top_fade=False
    )

    before_mae = _seam_mae(rgba)
    rgba = _circular_lr_blend(rgba, half_band=4)
    after_mae = _seam_mae(rgba)

    rgba_u8 = np.clip(np.round(rgba), 0, 255).astype(np.uint8)
    out_im = Image.fromarray(rgba_u8, mode="RGBA").resize(
        (2048, 1024), Image.Resampling.LANCZOS
    )
    out_arr = _circular_lr_blend(np.asarray(out_im, dtype=np.float32), half_band=2)
    out_im = Image.fromarray(np.clip(np.round(out_arr), 0, 255).astype(np.uint8), mode="RGBA")
    out_arr = np.asarray(out_im, dtype=np.float32)
    final_mae = _seam_mae(out_arr)

    out_path = os.path.join(OUT_DIR, "T_SkylineRing_Silhouette_RGBA.png")
    out_im.save(out_path, format="PNG")
    print(
        f"[Silhouette] 2752x1376 -> 2048x1024 RGBA | LR seam MAE: {before_mae:.2f} -> {after_mae:.2f} -> resized {final_mae:.2f} | {out_path}"
    )
    return out_path, out_arr


def process_rainy_city():
    src_path = os.path.join(RAW_DIR, "城市.jpg")
    im = Image.open(src_path).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)

    # Crop top 160 pure-black rows -> 2752x1376 (exact 2.000:1)
    arr = arr[160:, :, :]
    h, w, _ = arr.shape
    raw_mae = _seam_mae(arr)

    # Roll horizontally by W // 2 so the old seam moves to x = W // 2,
    # then cross-fade a 220px raised-cosine band centered at W // 2 using the original un-rolled interior.
    rolled = np.roll(arr, w // 2, axis=1)
    half_fade = 110
    center = w // 2
    x_idx = np.arange(w, dtype=np.float32)
    dist = np.abs(x_idx - center)
    w_orig = np.where(
        dist < half_fade,
        0.5 * (1.0 + np.cos(np.pi * dist / float(half_fade))),
        0.0,
    ).astype(np.float32)[None, :, None]
    seamless_rgb = rolled * (1.0 - w_orig) + arr * w_orig

    rgba = _extract_silhouette_rgba(
        seamless_rgb, lum_low=3.0, lum_high=22.0, fill_rgb=(16.0, 26.0, 40.0), top_fade=True
    )
    rgba = _circular_lr_blend(rgba, half_band=4)
    after_mae = _seam_mae(rgba)

    rgba_u8 = np.clip(np.round(rgba), 0, 255).astype(np.uint8)
    out_im = Image.fromarray(rgba_u8, mode="RGBA").resize(
        (2048, 1024), Image.Resampling.LANCZOS
    )
    out_arr = _circular_lr_blend(np.asarray(out_im, dtype=np.float32), half_band=2)
    out_im = Image.fromarray(np.clip(np.round(out_arr), 0, 255).astype(np.uint8), mode="RGBA")
    out_arr = np.asarray(out_im, dtype=np.float32)
    final_mae = _seam_mae(out_arr)

    out_path = os.path.join(OUT_DIR, "T_SkylineRing_RainyCity_RGBA.png")
    out_im.save(out_path, format="PNG")
    print(
        f"[RainyCity] 2752x1376 -> 2048x1024 RGBA | LR seam MAE: raw {raw_mae:.2f} -> wrapped {after_mae:.2f} -> resized {final_mae:.2f} | {out_path}"
    )
    return out_path, out_arr


def process_night_city():
    src_path = os.path.join(RAW_DIR, "Cyberpunk_megacity_skyline_at_night_a47e7ced_2K.jpg")
    im = Image.open(src_path).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)

    # Crop top 160 pure-black rows -> 2752x1376 (exact 2.000:1)
    arr = arr[160:, :, :]
    h, w, _ = arr.shape
    raw_mae = _seam_mae(arr)

    arr = _circular_lr_blend(arr, half_band=16)
    wrapped_mae = _seam_mae(arr)

    # Vertical smoothstep mist alpha ramp: empty sky fades out smoothly without punching holes in dark towers
    y_coords = np.arange(h, dtype=np.float32)[:, None]
    alpha_1d = _smoothstep(260.0, 520.0, y_coords)
    alpha = np.broadcast_to(alpha_1d, (h, w)).copy()

    bg_mask = alpha <= 0.01
    fill_arr = np.array((10.0, 18.0, 28.0), dtype=np.float32)[None, None, :]
    out_rgb = np.where(bg_mask[:, :, None], fill_arr, arr)

    rgba = np.concatenate([out_rgb, (alpha * 255.0)[:, :, None]], axis=2)
    rgba_u8 = np.clip(np.round(rgba), 0, 255).astype(np.uint8)
    out_im = Image.fromarray(rgba_u8, mode="RGBA").resize(
        (2048, 1024), Image.Resampling.LANCZOS
    )
    out_arr = _circular_lr_blend(np.asarray(out_im, dtype=np.float32), half_band=2)
    out_im = Image.fromarray(np.clip(np.round(out_arr), 0, 255).astype(np.uint8), mode="RGBA")
    out_arr = np.asarray(out_im, dtype=np.float32)
    final_mae = _seam_mae(out_arr)

    out_path = os.path.join(OUT_DIR, "T_SkylineRing_NightCity_RGBA.png")
    out_im.save(out_path, format="PNG")
    print(
        f"[NightCity] 2752x1376 -> 2048x1024 RGBA | LR seam MAE: raw {raw_mae:.2f} -> wrapped {wrapped_mae:.2f} -> resized {final_mae:.2f} | {out_path}"
    )
    return out_path, out_arr


def process_pano360():
    src_path = os.path.join(RAW_DIR, "41全景_2K.jpg")
    im = Image.open(src_path).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)
    h, w, _ = arr.shape
    raw_mae = _seam_mae(arr)

    arr = _circular_lr_blend(arr, half_band=16)
    wrapped_mae = _seam_mae(arr)

    # Silky vertical atmospheric mist alpha ramp above tallest beacon (y=300)
    y_coords = np.arange(h, dtype=np.float32)[:, None]
    alpha_1d = _smoothstep(140.0, 290.0, y_coords)
    alpha = np.broadcast_to(alpha_1d, (h, w)).copy()

    bg_mask = alpha <= 0.01
    fill_arr = np.array((10.0, 18.0, 28.0), dtype=np.float32)[None, None, :]
    out_rgb = np.where(bg_mask[:, :, None], fill_arr, arr)

    rgba = np.concatenate([out_rgb, (alpha * 255.0)[:, :, None]], axis=2)
    rgba_u8 = np.clip(np.round(rgba), 0, 255).astype(np.uint8)
    out_im = Image.fromarray(rgba_u8, mode="RGBA").resize(
        (4096, 1024), Image.Resampling.LANCZOS
    )
    out_arr = _circular_lr_blend(np.asarray(out_im, dtype=np.float32), half_band=2)
    out_im = Image.fromarray(np.clip(np.round(out_arr), 0, 255).astype(np.uint8), mode="RGBA")
    out_arr = np.asarray(out_im, dtype=np.float32)
    final_mae = _seam_mae(out_arr)

    out_path = os.path.join(OUT_DIR, "T_SkylineRing_Pano360_RGBA.png")
    out_im.save(out_path, format="PNG")
    print(
        f"[Pano360] {w}x{h} -> 4096x1024 RGBA | LR seam MAE: raw {raw_mae:.2f} -> wrapped {wrapped_mae:.2f} -> resized {final_mae:.2f} | {out_path}"
    )
    return out_path, out_arr


def process_aerial_floor():
    src_path = os.path.join(RAW_DIR, "11地.jpg")
    im = Image.open(src_path).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)
    h, w, _ = arr.shape
    if (w, h) != (2048, 2048):
        im = im.resize((2048, 2048), Image.Resampling.LANCZOS)
        arr = np.asarray(im, dtype=np.float32)

    raw_lr = _seam_mae(arr)
    raw_tb = _tb_seam_mae(arr)
    arr = _circular_lr_blend(arr, half_band=24)
    arr = _circular_tb_blend(arr, half_band=24)
    after_lr = _seam_mae(arr)
    after_tb = _tb_seam_mae(arr)

    out_path = os.path.join(OUT_DIR, "T_CityAbyssFloor_Aerial_2K.png")
    Image.fromarray(np.clip(np.round(arr), 0, 255).astype(np.uint8), mode="RGB").save(
        out_path, format="PNG"
    )
    print(
        f"[AerialFloor] {w}x{h} -> 2048x2048 RGB | LR MAE: {raw_lr:.2f}->{after_lr:.2f}, TB MAE: {raw_tb:.2f}->{after_tb:.2f} | {out_path}"
    )
    return out_path, arr


def build_pano360_qa_preview(sky_4k_arr, pano_rgba_arr):
    # Composite 4096x1024 Pano360 onto lower-horizon band of 4096x2048 SkyDome (y=680..1704)
    bg = sky_4k_arr[680:1704, :, :]
    fg_rgb = pano_rgba_arr[:, :, :3]
    fg_a = pano_rgba_arr[:, :, 3:4] / 255.0
    comp = fg_rgb * fg_a + bg * (1.0 - fg_a)
    comp_u8 = np.clip(np.round(comp), 0, 255).astype(np.uint8)

    # Top: full 4096x1024 pano scaled to 1600x400
    top_panel = Image.fromarray(comp_u8, mode="RGB").resize((1600, 400), Image.Resampling.LANCZOS)

    # Bottom-left: central giant arch + skyscrapers transition (800x400)
    arch_crop = comp_u8[160:680, 1480:2520]  # 1040x520 (2:1)
    arch_panel = Image.fromarray(arch_crop, mode="RGB").resize((800, 400), Image.Resampling.LANCZOS)

    # Bottom-right: rolled horizontal wrap seam at center (800x400)
    comp_rolled = np.roll(comp_u8, 2048, axis=1)
    seam_crop = comp_rolled[180:700, 1528:2568]  # centered at x=2048
    seam_panel = Image.fromarray(seam_crop, mode="RGB").resize((800, 400), Image.Resampling.LANCZOS)

    canvas = Image.new("RGB", (1600, 800))
    canvas.paste(top_panel, (0, 0))
    canvas.paste(arch_panel, (0, 400))
    canvas.paste(seam_panel, (800, 400))

    os.makedirs(os.path.dirname(PANO360_PREVIEW_PATH), exist_ok=True)
    canvas.save(PANO360_PREVIEW_PATH, format="PNG")
    print(f"[QA Preview] Saved 360 pano preview (1600x800) -> {PANO360_PREVIEW_PATH}")


def build_qa_preview(sky_4k_arr, fg_rgba_arr, out_preview_path, bridge_box, seam_y_slice):
    # Downscale sky to 2048x1024 to match ring size
    sky_2k = np.asarray(
        Image.fromarray(np.clip(np.round(sky_4k_arr), 0, 255).astype(np.uint8), mode="RGB").resize(
            (2048, 1024), Image.Resampling.LANCZOS
        ),
        dtype=np.float32,
    )

    fg_rgb = fg_rgba_arr[:, :, :3]
    fg_a = (fg_rgba_arr[:, :, 3:4] / 255.0)
    comp = fg_rgb * fg_a + sky_2k * (1.0 - fg_a)
    comp_u8 = np.clip(np.round(comp), 0, 255).astype(np.uint8)

    # 1. Full composite (scaled to 1600x800)
    top_panel = Image.fromarray(comp_u8, mode="RGB").resize((1600, 800), Image.Resampling.LANCZOS)

    # 2. Zoomed crop 1: Megacity / bridge horizon
    y0, y1, x0, x1 = bridge_box
    bridge_crop = comp_u8[y0:y1, x0:x1]
    bridge_panel = Image.fromarray(bridge_crop, mode="RGB").resize((800, 400), Image.Resampling.NEAREST)

    # 3. Zoomed crop 2: Horizontal wrap seam rolled by W//2 (center of this crop is the seam!)
    comp_rolled = np.roll(comp_u8, 1024, axis=1)
    sy0, sy1 = seam_y_slice
    seam_crop = comp_rolled[sy0:sy1, 624:1424]
    seam_panel = Image.fromarray(seam_crop, mode="RGB").resize((800, 400), Image.Resampling.NEAREST)

    canvas = Image.new("RGB", (1600, 1200))
    canvas.paste(top_panel, (0, 0))
    canvas.paste(bridge_panel, (0, 800))
    canvas.paste(seam_panel, (800, 800))

    os.makedirs(os.path.dirname(out_preview_path), exist_ok=True)
    canvas.save(out_preview_path, format="PNG")
    print(f"[QA Preview] Saved composite preview (1600x1200) -> {out_preview_path}")


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    _, sky_arr = process_skydome()
    _, sil_arr = process_silhouette()
    process_rainy_city()
    _, nc_arr = process_night_city()
    _, pano_arr = process_pano360()
    process_aerial_floor()
    build_qa_preview(sky_arr, sil_arr, PREVIEW_PATH, (260, 660, 960, 1760), (320, 720))
    build_qa_preview(sky_arr, nc_arr, NIGHTCITY_PREVIEW_PATH, (260, 660, 1180, 1980), (320, 720))
    build_pano360_qa_preview(sky_arr, pano_arr)


if __name__ == "__main__":
    main()
