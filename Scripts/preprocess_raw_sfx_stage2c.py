"""
Pure-Python offline SFX preprocessor for Stage 2C (Phase 2 stub fill).
Reads raw WAVs under D:/UE5/GAS/rawAssets/ (without modifying originals)
and exports clean mono 48kHz 16-bit PCM WAVs to D:/UE5/GAS/rawAssets/_processed/.
"""

import array
import math
import os
import struct
import wave
from typing import List, Tuple

RAW_ROOT = r"D:\UE5\GAS\rawAssets"
OUT_ROOT = r"D:\UE5\GAS\rawAssets\_processed"
TARGET_SR = 48000
MAX_AMP = 32767.0


def db_to_lin(db: float) -> float:
    return math.pow(10.0, db / 20.0)


def lin_to_db(lin: float) -> float:
    if lin <= 1e-6:
        return -96.0
    return 20.0 * math.log10(lin)


def resample_linear(samples: List[float], src_sr: int, dst_sr: int) -> List[float]:
    if src_sr == dst_sr or not samples:
        return samples
    ratio = src_sr / float(dst_sr)
    out_len = max(1, int(len(samples) / ratio))
    out = [0.0] * out_len
    n = len(samples)
    for i in range(out_len):
        pos = i * ratio
        idx = int(pos)
        frac = pos - idx
        s0 = samples[min(idx, n - 1)]
        s1 = samples[idx + 1] if idx + 1 < n else s0
        out[i] = s0 + (s1 - s0) * frac
    return out


def read_wav_float(path: str) -> Tuple[List[List[float]], int]:
    """Reads 16/24/32-bit PCM WAV as per-channel float lists in [-1.0, 1.0], resampled to 48kHz."""
    with wave.open(path, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        nf = w.getnframes()
        raw = w.readframes(nf)

    channels: List[List[float]] = [[] for _ in range(ch)]
    if sw == 2:
        arr = array.array("h", raw)
        for c in range(ch):
            channels[c] = [s / 32768.0 for s in arr[c::ch]]
    elif sw == 3:
        stride = 3 * ch
        for c in range(ch):
            col = []
            offset = c * 3
            for i in range(nf):
                b = raw[i * stride + offset : i * stride + offset + 3]
                val = int.from_bytes(b, byteorder="little", signed=True)
                col.append(val / 8388608.0)
            channels[c] = col
    elif sw == 4:
        fmt = f"<{nf * ch}i"
        vals = struct.unpack(fmt, raw)
        for c in range(ch):
            channels[c] = [s / 2147483648.0 for s in vals[c::ch]]
    else:
        raise ValueError(f"Unsupported sample width {sw} bytes in {path}")

    if sr != TARGET_SR:
        channels = [resample_linear(chan, sr, TARGET_SR) for chan in channels]
        sr = TARGET_SR
    return channels, sr


def to_mono(channels: List[List[float]]) -> List[float]:
    if len(channels) == 1:
        return list(channels[0])
    n = len(channels[0])
    inv = 1.0 / float(len(channels))
    return [sum(channels[c][i] for c in range(len(channels))) * inv for i in range(n)]


def slice_samples(samples: List[float], start_sec: float, end_sec: float, sr: int = TARGET_SR) -> List[float]:
    s = max(0, int(round(start_sec * sr)))
    e = min(len(samples), int(round(end_sec * sr)))
    return samples[s:e]


def remove_dc(samples: List[float]) -> List[float]:
    if not samples:
        return samples
    mean = sum(samples) / float(len(samples))
    return [v - mean for v in samples]


def trim_silence(
    samples: List[float],
    sr: int = TARGET_SR,
    thresh_db: float = -52.0,
    pad_pre_ms: float = 4.0,
    pad_post_ms: float = 20.0,
) -> List[float]:
    if not samples:
        return samples
    thresh = db_to_lin(thresh_db)
    n = len(samples)
    first = 0
    while first < n and abs(samples[first]) < thresh:
        first += 1
    if first >= n:
        return samples
    last = n - 1
    while last > first and abs(samples[last]) < thresh:
        last -= 1
    pre = int(round(pad_pre_ms * 0.001 * sr))
    post = int(round(pad_post_ms * 0.001 * sr))
    return samples[max(0, first - pre) : min(n, last + 1 + post)]


def apply_fades(
    samples: List[float],
    sr: int = TARGET_SR,
    fade_in_ms: float = 3.0,
    fade_out_ms: float = 15.0,
) -> List[float]:
    out = list(samples)
    n = len(out)
    fi = min(n // 2, int(round(fade_in_ms * 0.001 * sr)))
    fo = min(n // 2, int(round(fade_out_ms * 0.001 * sr)))
    for i in range(fi):
        out[i] *= i / float(max(1, fi))
    for i in range(fo):
        idx = n - 1 - i
        out[idx] *= i / float(max(1, fo))
    return out


def biquad_lowpass(
    samples: List[float],
    cutoff_hz: float = 3500.0,
    q: float = 0.7071,
    sr: int = TARGET_SR,
) -> List[float]:
    """2-pole RBJ Butterworth low-pass filter to warm/muffle harsh bullet transients."""
    if not samples:
        return samples
    w0 = 2.0 * math.pi * cutoff_hz / float(sr)
    cos_w0 = math.cos(w0)
    sin_w0 = math.sin(w0)
    alpha = sin_w0 / (2.0 * q)

    b0 = (1.0 - cos_w0) * 0.5
    b1 = 1.0 - cos_w0
    b2 = (1.0 - cos_w0) * 0.5
    a0 = 1.0 + alpha
    a1 = -2.0 * cos_w0
    a2 = 1.0 - alpha

    b0 /= a0
    b1 /= a0
    b2 /= a0
    a1 /= a0
    a2 /= a0

    x1 = x2 = y1 = y2 = 0.0
    out = [0.0] * len(samples)
    for i, x0 in enumerate(samples):
        y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1 = x1, x0
        y2, y1 = y1, y0
        out[i] = y0
    return out


def compute_stats(samples: List[float]) -> Tuple[float, float]:
    if not samples:
        return -96.0, -96.0
    pk = max(abs(v) for v in samples)
    sq = sum(v * v for v in samples) / float(len(samples))
    rms = math.sqrt(sq)
    return lin_to_db(pk), lin_to_db(rms)


def compute_active_rms(samples: List[float], gate_db: float = -42.0) -> float:
    gate = db_to_lin(gate_db)
    active = [v * v for v in samples if abs(v) >= gate]
    if not active:
        active = [v * v for v in samples]
    return math.sqrt(sum(active) / float(max(1, len(active))))


def normalize_peak_db(samples: List[float], target_db: float) -> List[float]:
    if not samples:
        return samples
    pk = max(abs(v) for v in samples)
    if pk <= 1e-6:
        return samples
    gain = db_to_lin(target_db) / pk
    return [max(-0.999, min(0.999, v * gain)) for v in samples]


def normalize_rms_with_limiter(
    samples: List[float],
    target_rms_db: float = -20.0,
    ceiling_db: float = -3.0,
) -> List[float]:
    if not samples:
        return samples
    cur_rms = compute_active_rms(samples)
    if cur_rms <= 1e-6:
        return samples
    gain = db_to_lin(target_rms_db) / cur_rms
    ceil = db_to_lin(ceiling_db)
    knee_start = ceil * 0.80
    headroom = max(1e-5, ceil - knee_start)
    out = []
    for v in samples:
        s = v * gain
        av = abs(s)
        if av > knee_start:
            sgn = 1.0 if s >= 0.0 else -1.0
            av = knee_start + headroom * math.tanh((av - knee_start) / headroom)
            s = sgn * min(ceil, av)
        out.append(s)
    return out


def write_wav_mono_48k_16bit(path: str, samples: List[float], sr: int = TARGET_SR) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    pcm = array.array(
        "h",
        [max(-32767, min(32767, int(round(v * MAX_AMP)))) for v in samples],
    )
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


def process_clip(
    rel_src: str,
    out_name: str,
    slice_sec: Tuple[float, float] = None,
    lowpass_hz: float = None,
    peak_db: float = None,
    rms_target_db: float = None,
    ceiling_db: float = -3.0,
    fade_in_ms: float = 3.0,
    fade_out_ms: float = 15.0,
    trim: bool = True,
) -> Tuple[str, float, float, float]:
    src_path = os.path.join(RAW_ROOT, rel_src)
    if not os.path.isfile(src_path):
        raise FileNotFoundError(f"Missing raw WAV: {src_path}")

    channels, sr = read_wav_float(src_path)
    mono = to_mono(channels)
    if slice_sec is not None:
        mono = slice_samples(mono, slice_sec[0], slice_sec[1], sr)
    mono = remove_dc(mono)
    if trim:
        mono = trim_silence(mono, sr=sr)
    if lowpass_hz is not None:
        mono = biquad_lowpass(mono, cutoff_hz=lowpass_hz, q=0.7071, sr=sr)
    mono = apply_fades(mono, sr=sr, fade_in_ms=fade_in_ms, fade_out_ms=fade_out_ms)

    if rms_target_db is not None:
        mono = normalize_rms_with_limiter(mono, target_rms_db=rms_target_db, ceiling_db=ceiling_db)
    elif peak_db is not None:
        mono = normalize_peak_db(mono, peak_db)

    out_path = os.path.join(OUT_ROOT, out_name)
    write_wav_mono_48k_16bit(out_path, mono, sr=sr)
    dur = len(mono) / float(sr)
    pk_db, rms_db = compute_stats(mono)
    return out_name, dur, pk_db, rms_db


def main():
    os.makedirs(OUT_ROOT, exist_ok=True)
    jobs = [
        # 1. Footstep Water (4 slices from 2 long recordings, peak -3.0 dBFS)
        dict(rel_src=r"反馈\地面反馈\脚步\footstep_water1.wav", out_name="SFX_Footstep_Water_01.wav", slice_sec=(1.70, 2.12), peak_db=-3.0, fade_in_ms=5.0, fade_out_ms=25.0),
        dict(rel_src=r"反馈\地面反馈\脚步\footstep_water1.wav", out_name="SFX_Footstep_Water_02.wav", slice_sec=(2.70, 3.15), peak_db=-3.0, fade_in_ms=5.0, fade_out_ms=25.0),
        dict(rel_src=r"反馈\地面反馈\脚步\footstep_water1.wav", out_name="SFX_Footstep_Water_03.wav", slice_sec=(3.22, 3.72), peak_db=-3.0, fade_in_ms=5.0, fade_out_ms=25.0),
        dict(rel_src=r"反馈\地面反馈\脚步\footstep_water2.wav", out_name="SFX_Footstep_Water_04.wav", slice_sec=(2.32, 2.80), peak_db=-3.0, fade_in_ms=5.0, fade_out_ms=25.0),

        # 2. Land (4 clips, peak -2.5 dBFS)
        dict(rel_src=r"反馈\地面反馈\落地\land_concrete.wav", out_name="SFX_Land_Concrete_01.wav", peak_db=-2.5),
        dict(rel_src=r"反馈\地面反馈\落地\land_metal1.wav", out_name="SFX_Land_Metal_02.wav", peak_db=-2.5),
        dict(rel_src=r"反馈\地面反馈\落地\land_metal2.wav", out_name="SFX_Land_Metal_03.wav", peak_db=-2.5),
        dict(rel_src=r"反馈\地面反馈\落地\land_wetFloor.wav", out_name="SFX_Land_Water_02.wav", peak_db=-2.5),

        # 3. Bullet Impacts (8 clips, 2-pole low-pass @ 3500 Hz per note.md, peak -2.5 dBFS)
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_dust_concrecte_default.wav", out_name="SFX_Impact_Default_01.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_concrete.wav", out_name="SFX_Impact_Concrete_01.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_concrete2.wav", out_name="SFX_Impact_Concrete_02.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_metal1.wav", out_name="SFX_Impact_Metal_01.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_metal2.wav", out_name="SFX_Impact_Metal_02.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_metal3.wav", out_name="SFX_Impact_Metal_03.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_armor1.wav", out_name="SFX_Impact_EnemyArmor_01.wav", lowpass_hz=3500.0, peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\击中\kinectBulletHit_armor2.wav", out_name="SFX_Impact_EnemyArmor_02.wav", lowpass_hz=3500.0, peak_db=-2.5),

        # 4. Player Hurt (2 clips, peak -2.0 dBFS)
        dict(rel_src=r"反馈\枪互动\playerHurt_default1.wav", out_name="SFX_PlayerHurt_01.wav", peak_db=-2.0),
        dict(rel_src=r"反馈\枪互动\playerHurt_default2.wav", out_name="SFX_PlayerHurt_02.wav", peak_db=-2.0),

        # 5. Weapon Dry Fire & Pickup Ammo (3 clips, peak -2.5 dBFS)
        dict(rel_src=r"反馈\枪互动\没子弹1.wav", out_name="SFX_Weapon_DryFire_01.wav", peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\没子弹2.wav", out_name="SFX_Weapon_DryFire_02.wav", peak_db=-2.5),
        dict(rel_src=r"反馈\枪互动\拾取弹药.wav", out_name="SFX_Pickup_Ammo_01.wav", peak_db=-2.5),

        # 6. Enemy Roar (2 clips, RMS -20.0 dBFS + soft limiter -3.0 dBFS per note.md)
        dict(rel_src=r"反馈\robot_roar.wav", out_name="SFX_Enemy_Roar_01.wav", rms_target_db=-20.0, ceiling_db=-3.0),
        dict(rel_src=r"反馈\robot_roar2.wav", out_name="SFX_Enemy_Roar_02.wav", rms_target_db=-20.0, ceiling_db=-3.0),

        # 7. Heavy Door / Energy Gate (1 clip, RMS -18.0 dBFS + soft limiter -2.5 dBFS)
        dict(rel_src=r"反馈\门互动\能量门.wav", out_name="SFX_HeavyDoor_01.wav", rms_target_db=-18.0, ceiling_db=-2.5),
    ]

    print(f"[preprocess_stage2c] Processing {len(jobs)} files into {OUT_ROOT} ...")
    for j in jobs:
        name, dur, pk_db, rms_db = process_clip(**j)
        print(f"  OK {name:30s} | dur={dur:5.3f}s | peak={pk_db:6.2f} dBFS | rms={rms_db:6.2f} dBFS")
    print(f"[preprocess_stage2c] Completed {len(jobs)} WAV exports.")


if __name__ == "__main__":
    main()
