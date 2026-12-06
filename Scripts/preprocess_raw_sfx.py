"""
Pure-Python offline SFX preprocessor for Stage 2A.
Reads original WAVs under D:/UE5/GAS/rawAssets/ (without altering them) and outputs
clean 48kHz 16-bit PCM WAVs to D:/UE5/GAS/rawAssets/_processed/.
"""

import array
import math
import os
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


def read_wav_float(path: str) -> Tuple[List[List[float]], int]:
    """Reads a 16-bit PCM WAV as per-channel float lists normalized to [-1.0, 1.0]."""
    with wave.open(path, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        nf = w.getnframes()
        if sw != 2:
            raise ValueError(f"Unsupported sample width {sw} in {path}; expected 16-bit PCM.")
        raw = w.readframes(nf)
    arr = array.array("h", raw)
    channels = [[] for _ in range(ch)]
    for c in range(ch):
        channels[c] = [s / 32768.0 for s in arr[c::ch]]
    if sr != TARGET_SR:
        channels = [resample_linear(chan, sr, TARGET_SR) for chan in channels]
        sr = TARGET_SR
    return channels, sr


def resample_linear(samples: List[float], src_sr: int, dst_sr: int) -> List[float]:
    if src_sr == dst_sr or not samples:
        return samples
    ratio = src_sr / float(dst_sr)
    out_len = int(len(samples) / ratio)
    out = [0.0] * out_len
    n = len(samples)
    for i in range(out_len):
        pos = i * ratio
        idx = int(pos)
        frac = pos - idx
        s0 = samples[idx]
        s1 = samples[idx + 1] if idx + 1 < n else s0
        out[i] = s0 + (s1 - s0) * frac
    return out


def to_mono(channels: List[List[float]]) -> List[List[float]]:
    if len(channels) == 1:
        return [list(channels[0])]
    n = len(channels[0])
    inv = 1.0 / len(channels)
    mono = [sum(channels[c][i] for c in range(len(channels))) * inv for i in range(n)]
    return [mono]


def slice_channels(channels: List[List[float]], start_idx: int, end_idx: int) -> List[List[float]]:
    s = max(0, start_idx)
    e = min(len(channels[0]), end_idx)
    return [c[s:e] for c in channels]


def peak_abs(channels: List[List[float]]) -> float:
    p = 0.0
    for c in channels:
        for v in c:
            av = abs(v)
            if av > p:
                p = av
    return p


def normalize_peak_db(channels: List[List[float]], target_db: float) -> List[List[float]]:
    p = peak_abs(channels)
    if p <= 1e-6:
        return channels
    gain = db_to_lin(target_db) / p
    return [[max(-0.999, min(0.999, v * gain)) for v in c] for c in channels]


def remove_dc(channels: List[List[float]]) -> List[List[float]]:
    out = []
    for c in channels:
        if not c:
            out.append(c)
            continue
        mean = sum(c) / len(c)
        out.append([v - mean for v in c])
    return out


def apply_fades(channels: List[List[float]], fade_in_ms: float, fade_out_ms: float, sr: int = TARGET_SR) -> List[List[float]]:
    n = len(channels[0])
    fi = min(n // 2, int(sr * (fade_in_ms / 1000.0)))
    fo = min(n // 2, int(sr * (fade_out_ms / 1000.0)))
    out = [list(c) for c in channels]
    for c in out:
        for i in range(fi):
            c[i] *= (i / float(fi))
        for i in range(fo):
            idx = n - 1 - i
            c[idx] *= (i / float(fo))
    return out


def find_onset_idx(
    channels: List[List[float]],
    thresh_db: float,
    pre_pad_ms: float = 4.0,
    min_search_s: float = 0.0,
    sr: int = TARGET_SR,
) -> int:
    lin_th = db_to_lin(thresh_db)
    n = len(channels[0])
    start = max(0, int(min_search_s * sr))
    pad = int(sr * (pre_pad_ms / 1000.0))
    for i in range(start, n):
        amp = max(abs(channels[c][i]) for c in range(len(channels)))
        if amp >= lin_th:
            return max(start, i - pad)
    return start


def find_tail_idx(
    channels: List[List[float]],
    thresh_db: float,
    post_pad_ms: float = 40.0,
    window_ms: float = 20.0,
    min_end_s: float = 0.0,
    sr: int = TARGET_SR,
) -> int:
    lin_th = db_to_lin(thresh_db)
    n = len(channels[0])
    win = max(1, int(sr * (window_ms / 1000.0)))
    pad = int(sr * (post_pad_ms / 1000.0))
    min_idx = min(n, int(min_end_s * sr))
    for i in range(n - win, min_idx - 1, -win // 2):
        seg_pk = 0.0
        for c in channels:
            for j in range(max(0, i), min(n, i + win)):
                av = abs(c[j])
                if av > seg_pk:
                    seg_pk = av
        if seg_pk >= lin_th:
            return min(n, i + win + pad)
    return n


def find_valley_idx(
    channels: List[List[float]],
    search_start_s: float,
    search_end_s: float,
    window_ms: float = 40.0,
    sr: int = TARGET_SR,
) -> int:
    n = len(channels[0])
    s = max(0, int(search_start_s * sr))
    e = min(n, int(search_end_s * sr))
    win = max(1, int(sr * (window_ms / 1000.0)))
    step = max(1, win // 4)
    best_idx = (s + e) // 2
    best_rms = 1e9
    for i in range(s, max(s + 1, e - win), step):
        sq_sum = 0.0
        cnt = 0
        for c in channels:
            for j in range(i, min(n, i + win)):
                sq_sum += c[j] * c[j]
                cnt += 1
        rms = sq_sum / max(1, cnt)
        if rms < best_rms:
            best_rms = rms
            best_idx = i + win // 2
    return best_idx


def make_seamless_loop(channels: List[List[float]], xfade_s: float = 0.25, sr: int = TARGET_SR) -> List[List[float]]:
    n = len(channels[0])
    xf = min(n // 4, int(xfade_s * sr))
    body_len = n - xf
    out = []
    for c in channels:
        res = list(c[xf:])  # length = n - xf
        # Equal-power blend tail (last xf samples of res? Wait: blend tail of original onto start of loop)
        # Take original head [0:xf] (fade out) vs original tail [n-xf:n] -> put blended transition at start [0:xf]
        # Wait: cleaner method: output has body = [xf : n - xf] preceded by crossfade([n-xf:n] -> [0:xf])?
        # Equal-power crossfade so end of `res` (c[n-xf:n]) flows smoothly into start of `res` (c[xf:n]):
        # Put original tail c[0:xf] fading out over c[n-xf:n] at the END of the buffer (length = n - xf)!
        res = list(c[0:body_len])
        tail = c[body_len:n]
        for i in range(xf):
            t = i / float(xf)
            # Cosine / equal-power fade: end of tail fades out, start of head fades in -> no wait:
            # At index i in [0..xf), we want sample res[i] to seamlessly match tail[i] coming from body end!
            # Wait: tail[0] immediately follows res[body_len - 1] in the original recording!
            # So blending tail (weight 1 -> 0) with res[0:xf] (weight 0 -> 1) at position [0..xf) keeps sample[body_len-1] -> tail[0] 100% continuous!
            ang = t * (math.pi * 0.5)
            w_tail = math.cos(ang)
            w_head = math.sin(ang)
            res[i] = tail[i] * w_tail + res[i] * w_head
        out.append(res)
    return out


def measure_leading_silence_ms(channels: List[List[float]], thresh_db: float = -35.0, sr: int = TARGET_SR) -> float:
    th = db_to_lin(thresh_db)
    n = len(channels[0])
    for i in range(n):
        if max(abs(c[i]) for c in channels) >= th:
            return (i / float(sr)) * 1000.0
    return (n / float(sr)) * 1000.0


def write_wav(out_path: str, channels: List[List[float]], sr: int = TARGET_SR) -> None:
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    ch = len(channels)
    nf = len(channels[0])
    interleaved = array.array("h", [0] * (nf * ch))
    for i in range(nf):
        for c in range(ch):
            val = max(-0.9999, min(0.9999, channels[c][i]))
            interleaved[i * ch + c] = int(round(val * 32767.0))
    with wave.open(out_path, "wb") as w:
        w.setnchannels(ch)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(interleaved.tobytes())

    dur = nf / float(sr)
    pk_db = lin_to_db(peak_abs(channels))
    lead_ms = measure_leading_silence_ms(channels, -38.0, sr)
    print(f"  [OK] {os.path.basename(out_path):30s} | ch={ch} sr={sr} dur={dur:5.2f}s peak={pk_db:6.1f}dB lead(-38dB)={lead_ms:5.1f}ms")


def trim_standard(
    channels: List[List[float]],
    onset_db: float,
    tail_db: float,
    pre_ms: float = 3.0,
    fade_in_ms: float = 2.0,
    fade_out_ms: float = 35.0,
    target_peak_db: float = -2.0,
    min_search_s: float = 0.0,
) -> List[List[float]]:
    s = find_onset_idx(channels, onset_db, pre_ms, min_search_s=min_search_s)
    sub = slice_channels(channels, s, len(channels[0]))
    e = find_tail_idx(sub, tail_db, post_pad_ms=fade_out_ms)
    sub = slice_channels(sub, 0, e)
    sub = remove_dc(sub)
    sub = normalize_peak_db(sub, target_peak_db)
    sub = apply_fades(sub, fade_in_ms, fade_out_ms)
    return sub


def main() -> None:
    os.makedirs(OUT_ROOT, exist_ok=True)
    print("=== Stage 2A Offline SFX Preprocessing ===")

    # 1. HitMarker Crit (2D Stereo)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\命中反馈\命中提示_钻肉感.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_HitMarker_Crit_01.wav"),
        trim_standard(ch, onset_db=-32.0, tail_db=-44.0, pre_ms=2.0, fade_in_ms=1.0, fade_out_ms=25.0, target_peak_db=-1.5),
    )

    # 2. Player Dash (2D Stereo)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\dash喷气.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Player_Dash_01.wav"),
        trim_standard(ch, onset_db=-35.0, tail_db=-38.0, pre_ms=3.0, fade_in_ms=2.0, fade_out_ms=35.0, target_peak_db=-2.5),
    )

    # 3. Combat Alarm (Mono, usable in 2D or 3D)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\告警1.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Combat_Alarm_01.wav"),
        trim_standard(to_mono(ch), onset_db=-34.0, tail_db=-35.0, pre_ms=4.0, fade_in_ms=3.0, fade_out_ms=45.0, target_peak_db=-3.0),
    )

    # 4-5. Fire Light 01 & 02 (Mono, crisp gunshot start)
    for idx, fname in enumerate([r"反馈\枪互动\小口径单发1.wav", r"反馈\枪互动\小口径单发2.wav"], start=1):
        ch, _ = read_wav_float(os.path.join(RAW_ROOT, fname))
        write_wav(
            os.path.join(OUT_ROOT, f"SFX_Fire_Light_0{idx}.wav"),
            trim_standard(to_mono(ch), onset_db=-24.0, tail_db=-36.0, pre_ms=2.0, fade_in_ms=1.0, fade_out_ms=35.0, target_peak_db=-1.5),
        )

    # 6. Fire Med 01 (Mono, skip 1.0s weak pre-roll)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\枪互动\中型单发.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Fire_Med_01.wav"),
        trim_standard(to_mono(ch), onset_db=-18.0, tail_db=-32.0, pre_ms=3.0, fade_in_ms=1.5, fade_out_ms=40.0, target_peak_db=-1.0),
    )

    # 7-8. Fire Heavy 01 & 02 (Mono, skip 0.9s/1.3s weak pre-roll)
    for idx, fname in enumerate([r"反馈\枪互动\重型单发.wav", r"反馈\枪互动\重型单发2.wav"], start=1):
        ch, _ = read_wav_float(os.path.join(RAW_ROOT, fname))
        write_wav(
            os.path.join(OUT_ROOT, f"SFX_Fire_Heavy_0{idx}.wav"),
            trim_standard(to_mono(ch), onset_db=-16.0, tail_db=-30.0, pre_ms=3.0, fade_in_ms=1.5, fade_out_ms=45.0, target_peak_db=-1.0),
        )

    # 9-12. ChargeUp + Explosion 01 & 02 (split each 6s file cleanly at its valley)
    charge_specs = [
        (1, r"反馈\枪互动\蓄力爆炸.wav", 2.0, 2.75),
        (2, r"反馈\枪互动\蓄力爆炸2.wav", 1.7, 2.25),
    ]
    for idx, fname, v_start, v_end in charge_specs:
        ch, _ = read_wav_float(os.path.join(RAW_ROOT, fname))
        mono = to_mono(ch)
        split = find_valley_idx(mono, v_start, v_end)

        charge_part = slice_channels(mono, 0, split)
        charge_clean = trim_standard(charge_part, onset_db=-50.0, tail_db=-55.0, pre_ms=0.0, fade_in_ms=10.0, fade_out_ms=45.0, target_peak_db=-6.0)
        write_wav(os.path.join(OUT_ROOT, f"SFX_ChargeUp_0{idx}.wav"), charge_clean)

        exp_part = slice_channels(mono, split, len(mono[0]))
        exp_clean = trim_standard(exp_part, onset_db=-20.0, tail_db=-28.0, pre_ms=3.0, fade_in_ms=1.5, fade_out_ms=70.0, target_peak_db=-1.0)
        write_wav(os.path.join(OUT_ROOT, f"SFX_Explosion_0{idx}.wav"), exp_clean)

    # 13-16. Concrete Footsteps (split 2 steps out of each file)
    step_specs = [
        (r"反馈\地面反馈\混凝土脚步.boot_walking_footste_#3-1796288475873.wav", 0.0, 0.50, 0.75, 1),
        (r"反馈\地面反馈\混凝土脚步.脚步1.wav", 0.24, 0.55, 0.75, 3),
    ]
    for fname, pre_skip_s, v_start, v_end, start_out_idx in step_specs:
        ch, _ = read_wav_float(os.path.join(RAW_ROOT, fname))
        mono = to_mono(ch)
        split = find_valley_idx(mono, v_start, v_end)
        s1_start = int(pre_skip_s * TARGET_SR)
        step1 = slice_channels(mono, s1_start, split)
        step2 = slice_channels(mono, split, len(mono[0]))

        write_wav(
            os.path.join(OUT_ROOT, f"SFX_Step_Concrete_0{start_out_idx}.wav"),
            trim_standard(step1, onset_db=-26.0, tail_db=-32.0, pre_ms=3.0, fade_in_ms=2.0, fade_out_ms=25.0, target_peak_db=-6.0),
        )
        write_wav(
            os.path.join(OUT_ROOT, f"SFX_Step_Concrete_0{start_out_idx + 1}.wav"),
            trim_standard(step2, onset_db=-26.0, tail_db=-32.0, pre_ms=3.0, fade_in_ms=2.0, fade_out_ms=25.0, target_peak_db=-6.0),
        )

    # 17. Metal Footstep
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\地面反馈\脚步_铁板.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Step_Metal_01.wav"),
        trim_standard(to_mono(ch), onset_db=-28.0, tail_db=-30.0, pre_ms=3.0, fade_in_ms=2.0, fade_out_ms=35.0, target_peak_db=-6.0),
    )

    # 18. Land Metal
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\地面反馈\坠地_铁板.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Land_Metal_01.wav"),
        trim_standard(to_mono(ch), onset_db=-24.0, tail_db=-28.0, pre_ms=3.0, fade_in_ms=2.0, fade_out_ms=110.0, target_peak_db=-2.0),
    )

    # 19. Land Water
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\地面反馈\坠地_水池.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Land_Water_01.wav"),
        trim_standard(to_mono(ch), onset_db=-24.0, tail_db=-28.0, pre_ms=3.0, fade_in_ms=2.0, fade_out_ms=110.0, target_peak_db=-2.0),
    )

    # 20. Env Neon Hum Loop (Mono, seamless crossfade, boost to -16dB peak)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"环境音\电灯滋滋声.wav"))
    neon = make_seamless_loop(remove_dc(to_mono(ch)), xfade_s=0.30)
    neon = normalize_peak_db(neon, -16.0)
    write_wav(os.path.join(OUT_ROOT, "SFX_Env_NeonHum_Loop.wav"), neon)

    # 21. Env Steam Pipe Loop (Mono, seamless crossfade, normalize to -14dB peak)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"环境音\蒸汽管道喷.wav"))
    steam = make_seamless_loop(remove_dc(to_mono(ch)), xfade_s=0.30)
    steam = normalize_peak_db(steam, -14.0)
    write_wav(os.path.join(OUT_ROOT, "SFX_Env_SteamPipe_Loop.wav"), steam)

    # 22. Shotgun Fire (Dragonbreath, Mono crisp onset)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\枪互动\shotgunFire.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Fire_Shotgun_01.wav"),
        trim_standard(to_mono(ch), onset_db=-22.0, tail_db=-34.0, pre_ms=2.0, fade_in_ms=1.0, fade_out_ms=45.0, target_peak_db=-1.0),
    )

    # 23. Rocket / Heavy Homing Cannon Fire (Mono crisp onset)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\枪互动\火箭筒发射.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Fire_Rocket_01.wav"),
        trim_standard(to_mono(ch), onset_db=-24.0, tail_db=-34.0, pre_ms=2.0, fade_in_ms=1.5, fade_out_ms=55.0, target_peak_db=-1.0),
    )

    # 24. HitMarker Normal (2D Stereo)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\枪互动\击中\弱点打击_普通.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_HitMarker_Normal_01.wav"),
        trim_standard(ch, onset_db=-24.0, tail_db=-38.0, pre_ms=2.0, fade_in_ms=1.0, fade_out_ms=25.0, target_peak_db=-1.5),
    )

    # 25-28. Kill Confirm 01..04 (2D Stereo, skip leading ~0.45s ambient tail before chime)
    kill_files = [
        r"反馈\枪互动\击中\重型击杀确认.wav",
        r"反馈\枪互动\击中\重型击杀确认2.wav",
        r"反馈\枪互动\击中\重型击杀确认3.wav",
        r"反馈\枪互动\击中\重型击杀确认4.wav",
    ]
    for idx, fname in enumerate(kill_files, start=1):
        ch, _ = read_wav_float(os.path.join(RAW_ROOT, fname))
        write_wav(
            os.path.join(OUT_ROOT, f"SFX_KillConfirm_0{idx}.wav"),
            trim_standard(ch, onset_db=-20.0, tail_db=-36.0, pre_ms=2.0, fade_in_ms=1.5, fade_out_ms=45.0, target_peak_db=-1.5, min_search_s=0.45),
        )

    # 29. Dash Ready (2D Stereo)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\dash蓄力完成.wav"))
    write_wav(
        os.path.join(OUT_ROOT, "SFX_Dash_Ready_01.wav"),
        trim_standard(ch, onset_db=-28.0, tail_db=-38.0, pre_ms=2.0, fade_in_ms=1.5, fade_out_ms=35.0, target_peak_db=-2.0),
    )

    # 30. Slide Concrete Loop (Mono, slice steady 4s segment + seamless crossfade)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\地面反馈\滑铲_水泥地.wav"))
    slide_conc_seg = slice_channels(to_mono(ch), int(1.0 * TARGET_SR), int(5.0 * TARGET_SR))
    slide_conc_loop = make_seamless_loop(remove_dc(slide_conc_seg), xfade_s=0.25)
    slide_conc_loop = normalize_peak_db(slide_conc_loop, -8.0)
    write_wav(os.path.join(OUT_ROOT, "SFX_Slide_Concrete_Loop.wav"), slide_conc_loop)

    # 31. Slide Default Loop (Mono, seamless crossfade + normalize)
    ch, _ = read_wav_float(os.path.join(RAW_ROOT, r"反馈\地面反馈\滑铲_草.wav"))
    slide_def_loop = make_seamless_loop(remove_dc(to_mono(ch)), xfade_s=0.25)
    slide_def_loop = normalize_peak_db(slide_def_loop, -8.0)
    write_wav(os.path.join(OUT_ROOT, "SFX_Slide_Default_Loop.wav"), slide_def_loop)

    print("=== Done: 31 processed WAVs ===")


if __name__ == "__main__":
    main()
