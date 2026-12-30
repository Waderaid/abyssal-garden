#!/usr/bin/env python3
"""Download and process verified Public Domain / CC0 real ocean recordings into:
1. Seamless 48 kHz Ogg Vorbis stems for the Quest 3 Spatial Atmos 7.1.4 + 3D Object engine.
2. A 30 s seamless 6-channel 5.1 Dolby Digital Plus (E-AC-3, 640 kbps, 48 kHz) MP4 ocean bed.
3. Optional ITU-R BS.2076 ADM BWF 12-channel 7.1.4 master WAV (--export-adm <path.wav>).
"""

from __future__ import annotations

import argparse
import os
import struct
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np

SR = 48000

STEM_SOURCES: List[Dict] = [
    {
        "name": "ocean_deep_bed",
        "urls": ["https://archive.org/download/aporee_44373_50462/1618underjetty.ogg"],
        "channels": 2,
        "start_s": 8.0,
        "duration_s": 24.0,
        "fade_s": 2.0,
        "target_rms_db": -20.0,
        "filter": "highpass=f=24,lowpass=f=2600",
        "bitrate": "128k",
        "loop": True,
    },
    {
        "name": "ocean_surround_bed",
        "urls": ["https://archive.org/download/aporee_61134_70282/veskikivibeachunder.mp3"],
        "channels": 2,
        "start_s": 12.0,
        "duration_s": 24.0,
        "fade_s": 2.0,
        "target_rms_db": -21.0,
        "filter": "highpass=f=28,lowpass=f=3200",
        "bitrate": "128k",
        "loop": True,
    },
    {
        "name": "ocean_surface_waves",
        "urls": [
            "https://archive.org/download/aporee_69842_81323/WATRSurfOceanWavesSurfBeachRollingsurfontothebeachatTybeeIsland.mp3"
        ],
        "channels": 2,
        "start_s": 6.0,
        "duration_s": 20.0,
        "fade_s": 2.0,
        "target_rms_db": -19.5,
        # Gently sculpted for overhead underwater surf presence (warm air + swell)
        "filter": "highpass=f=45,lowpass=f=4200",
        "bitrate": "128k",
        "loop": True,
    },
    {
        "name": "reef_hydrophone",
        "urls": [
            "https://archive.org/download/aporee_53720_61407/791eHYKAKANCthuluhydrophonewaterrecording2105230396.mp3"
        ],
        "channels": 1,
        "start_s": 5.0,
        "duration_s": 18.0,
        "fade_s": 1.5,
        "target_rms_db": -21.0,
        "filter": "highpass=f=80,lowpass=f=9000",
        "bitrate": "96k",
        "loop": True,
    },
    {
        "name": "bubbles_underwater",
        "urls": [
            "https://archive.org/download/bubblessoundeffects/fbrj1-nmycb.mp3",
            "https://archive.org/download/766536-sadiquecat-sfx-underwater-like/766536__sadiquecat__sfx-underwater-like.mp3",
        ],
        "channels": 1,
        "start_s": 2.0,
        "duration_s": 14.0,
        "fade_s": 1.2,
        "target_rms_db": -20.0,
        "filter": "highpass=f=120,lowpass=f=5500",
        "bitrate": "96k",
        "loop": True,
    },
    {
        "name": "shipwreck_creak",
        "urls": ["https://archive.org/download/aporee_64887_74935/sventojihydro07251114.mp3"],
        "channels": 1,
        "start_s": 10.0,
        "duration_s": 16.0,
        "fade_s": 1.5,
        "target_rms_db": -21.0,
        "filter": "highpass=f=45,lowpass=f=3800",
        "bitrate": "96k",
        "loop": True,
    },
    {
        "name": "water_rush_swim",
        "urls": ["https://archive.org/download/aporee_30821_35445/hydropwier.ogg"],
        "channels": 1,
        "start_s": 8.0,
        "duration_s": 14.0,
        "fade_s": 1.5,
        "target_rms_db": -20.0,
        "filter": "highpass=f=55,lowpass=f=2400",
        "bitrate": "96k",
        "loop": True,
    },
    {
        "name": "whale_humpback",
        "urls": ["http://www.cetace.info/wp-content/uploads/2026/05/humpback.ogg"],
        "channels": 1,
        "start_s": 0.0,
        "duration_s": 22.0,
        "fade_s": 0.8,
        "target_rms_db": -18.5,
        "filter": "highpass=f=55,lowpass=f=4500",
        "bitrate": "80k",
        "loop": False,
    },
    {
        "name": "whale_blue",
        "urls": ["http://www.cetace.info/wp-content/uploads/2026/05/blue_whale.ogg"],
        "channels": 1,
        "start_s": 0.0,
        "duration_s": 16.0,
        "fade_s": 0.8,
        "target_rms_db": -18.0,
        "filter": "highpass=f=20,lowpass=f=1800",
        "bitrate": "80k",
        "loop": False,
    },
    {
        "name": "whale_52hz",
        "urls": ["http://www.cetace.info/wp-content/uploads/2026/05/52hz_whale.wav"],
        "channels": 1,
        "start_s": 0.0,
        "duration_s": 18.0,
        "fade_s": 0.8,
        "target_rms_db": -18.5,
        "filter": "highpass=f=25,lowpass=f=1600",
        "bitrate": "80k",
        "loop": False,
    },
]


def run(cmd: List[str]) -> None:
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"Command failed ({res.returncode}): {' '.join(cmd)}\n{res.stderr}")


def download(url: str, dst: Path) -> None:
    req = urllib.request.Request(
        url,
        headers={"User-Agent": "AbyssalGardenQuestVR/1.0 (https://github.com/Waderaid/abyssal-garden)"},
    )
    with urllib.request.urlopen(req, timeout=60) as resp:
        data = resp.read()
    if len(data) < 4096:
        raise RuntimeError(f"Downloaded file too small ({len(data)} bytes) from {url}")
    dst.write_bytes(data)


def decode_to_f32(path: Path, channels: int, start_s: float, duration_s: float, af: str) -> np.ndarray:
    cmd = [
        "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
        "-i", str(path),
        "-ss", f"{start_s:.3f}",
        "-t", f"{duration_s:.3f}",
        "-af", af,
        "-ac", str(channels),
        "-ar", str(SR),
        "-f", "f32le",
        "pipe:1",
    ]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if res.returncode != 0:
        raise RuntimeError(f"ffmpeg decode failed for {path}: {res.stderr.decode(errors='replace')}")
    arr = np.frombuffer(res.stdout, dtype=np.float32)
    if arr.size == 0:
        raise RuntimeError(f"Empty decoded audio from {path} at start={start_s}")
    frames = arr.size // channels
    return arr[: frames * channels].reshape((frames, channels)).copy()


def probe_duration(path: Path) -> float:
    cmd = [
        "ffprobe", "-v", "error",
        "-show_entries", "format=duration",
        "-of", "default=noprint_wrappers=1:nokey=1",
        str(path),
    ]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if res.returncode != 0:
        return 0.0
    try:
        return float(res.stdout.strip())
    except ValueError:
        return 0.0


def normalize_rms(pcm: np.ndarray, target_db: float, peak_limit_db: float = -1.5) -> np.ndarray:
    pcm = pcm - np.mean(pcm, axis=0, keepdims=True)
    # Tame isolated hydrophone bumps/clicks so true ambient loudness reaches target_db
    p99 = float(np.percentile(np.abs(pcm), 99.5)) + 1e-8
    clip_thr = p99 * 1.8
    pcm = clip_thr * np.tanh(pcm / clip_thr)
    rms = float(np.sqrt(np.mean(pcm * pcm) + 1e-12))
    target_rms = 10.0 ** (target_db / 20.0)
    out = pcm * (target_rms / rms)
    max_peak = 10.0 ** (peak_limit_db / 20.0)
    # Gentle soft limiter if a spike exceeds ceiling, preserving RMS warmth
    if float(np.max(np.abs(out))) > max_peak:
        out = max_peak * np.tanh(out / max_peak)
        rms2 = float(np.sqrt(np.mean(out * out) + 1e-12))
        if rms2 < target_rms * 0.7:
            out = np.clip(out * (target_rms / rms2), -max_peak, max_peak)
    return np.clip(out, -0.99, 0.99).astype(np.float32)


def make_seamless_loop(pcm: np.ndarray, fade_s: float) -> np.ndarray:
    fade = min(int(fade_s * SR), pcm.shape[0] // 3)
    if fade < 16 or pcm.shape[0] <= fade * 2:
        return pcm
    body_len = pcm.shape[0] - fade
    out = pcm[:body_len].copy()
    t = np.linspace(0.0, np.pi * 0.5, fade, dtype=np.float32)[:, None]
    # Equal-power crossfade from tail back into head
    tail = pcm[body_len:]
    head = pcm[:fade]
    out[:fade] = head * np.sin(t) + tail * np.cos(t)
    return out


def apply_oneshot_fades(pcm: np.ndarray, fade_s: float) -> np.ndarray:
    fade = min(int(fade_s * SR), pcm.shape[0] // 4)
    if fade < 16:
        return pcm
    t = np.linspace(0.0, 1.0, fade, dtype=np.float32)[:, None]
    ramp = np.sin(t * np.pi * 0.5)
    out = pcm.copy()
    out[:fade] *= ramp
    out[-fade:] *= ramp[::-1]
    return out


def encode_ogg(pcm: np.ndarray, out_path: Path, bitrate: str) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    ch = pcm.shape[1]
    cmd = [
        "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
        "-f", "f32le", "-ar", str(SR), "-ac", str(ch), "-i", "pipe:0",
        "-c:a", "libvorbis", "-b:a", bitrate,
        str(out_path),
    ]
    res = subprocess.run(cmd, input=pcm.tobytes(), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if res.returncode != 0:
        raise RuntimeError(f"ffmpeg ogg encode failed for {out_path}: {res.stderr.decode(errors='replace')}")


def tile_to_length(pcm: np.ndarray, total_frames: int) -> np.ndarray:
    reps = (total_frames + pcm.shape[0] - 1) // pcm.shape[0]
    return np.tile(pcm, (reps, 1))[:total_frames]


def one_pole_lowpass(x: np.ndarray, cutoff_hz: float) -> np.ndarray:
    alpha = 1.0 - np.exp(-2.0 * np.pi * cutoff_hz / SR)
    y = np.zeros_like(x, dtype=np.float32)
    state = np.zeros(x.shape[1] if x.ndim > 1 else 1, dtype=np.float32)
    if x.ndim == 1:
        s = 0.0
        for i in range(x.shape[0]):
            s += alpha * (float(x[i]) - s)
            y[i] = s
        return y
    for i in range(x.shape[0]):
        state += alpha * (x[i] - state)
        y[i] = state
    return y


def build_ddp_51(stems: Dict[str, np.ndarray], out_mp4: Path, duration_s: float = 30.0) -> None:
    """Build a 6-channel 5.1 Dolby Digital Plus (E-AC-3, 640 kbps, 48 kHz) MP4 bed."""
    n = int(duration_s * SR)
    deep = tile_to_length(stems["ocean_deep_bed"], n)
    surr = tile_to_length(stems["ocean_surround_bed"], n)
    surf = tile_to_length(stems["ocean_surface_waves"], n)
    reef = tile_to_length(stems["reef_hydrophone"], n)[:, 0]
    whale_h = stems["whale_humpback"][:, 0]
    whale_b = stems["whale_blue"][:, 0]

    # 5.1 ITU channel order for ffmpeg eac3: FL, FR, FC, LFE, BL, BR
    fl = 0.65 * deep[:, 0] + 0.25 * surf[:, 0] + 0.16 * reef
    fr = 0.65 * deep[:, 1] + 0.25 * surf[:, 1] + 0.16 * reef

    # Subtle distant whale calls placed in center/front-field + reef shimmer
    fc = 0.35 * (deep[:, 0] + deep[:, 1]) * 0.5 + 0.14 * reef
    w_start_h = int(4.0 * SR)
    w_end_h = min(n, w_start_h + whale_h.shape[0])
    fc[w_start_h:w_end_h] += 0.28 * whale_h[: w_end_h - w_start_h]

    w_start_b = int(17.5 * SR)
    w_end_b = min(n, w_start_b + whale_b.shape[0])
    fc[w_start_b:w_end_b] += 0.22 * whale_b[: w_end_b - w_start_b]

    # Sub-110 Hz deep abyssal ocean pressure in LFE
    mono_deep = 0.5 * (deep[:, 0] + deep[:, 1]) + 0.35 * (surr[:, 0] + surr[:, 1])
    lfe = one_pole_lowpass(mono_deep, 110.0) * 0.85

    # Surround rear bed combines Mäebe hydrophone + filtered overhead surf swell
    bl = 0.70 * surr[:, 0] + 0.28 * one_pole_lowpass(surf[:, 0], 1800.0)
    br = 0.70 * surr[:, 1] + 0.28 * one_pole_lowpass(surf[:, 1], 1800.0)

    mix = np.stack([fl, fr, fc, lfe, bl, br], axis=1).astype(np.float32)
    mix = make_seamless_loop(mix, 2.0)
    # Pad back to target duration if needed
    if mix.shape[0] < n:
        mix = tile_to_length(mix, n)
    mix = normalize_rms(mix, -18.5, peak_limit_db=-1.5)

    out_mp4.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        "ffmpeg", "-y", "-hide_banner", "-loglevel", "error",
        "-f", "f32le", "-ar", str(SR), "-ac", "6",
        "-channel_layout", "5.1(side)",
        "-i", "pipe:0",
        "-c:a", "eac3", "-b:a", "640k",
        "-movflags", "+faststart",
        str(out_mp4),
    ]
    res = subprocess.run(cmd, input=mix.tobytes(), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if res.returncode != 0:
        raise RuntimeError(f"ffmpeg E-AC-3 encode failed: {res.stderr.decode(errors='replace')}")


def build_adm_bwf_714(stems: Dict[str, np.ndarray], out_wav: Path, duration_s: float = 20.0) -> None:
    """Export an ITU-R BS.2076 ADM BWF 12-channel 7.1.4 master WAV with chna + axml metadata.

    Channels (12):
      0 FL, 1 FR, 2 FC, 3 LFE, 4 BL, 5 BR, 6 SL, 7 SR, 8 TFL, 9 TFR, 10 TBL, 11 TBR
    """
    n = int(duration_s * SR)
    deep = tile_to_length(stems["ocean_deep_bed"], n)
    surr = tile_to_length(stems["ocean_surround_bed"], n)
    surf = tile_to_length(stems["ocean_surface_waves"], n)
    reef = tile_to_length(stems["reef_hydrophone"], n)[:, 0]
    bub = tile_to_length(stems["bubbles_underwater"], n)[:, 0]
    creak = tile_to_length(stems["shipwreck_creak"], n)[:, 0]
    whale_h = stems["whale_humpback"][:, 0]

    fl = 0.65 * deep[:, 0] + 0.18 * reef
    fr = 0.65 * deep[:, 1] + 0.18 * reef
    fc = 0.25 * (deep[:, 0] + deep[:, 1]) + 0.25 * tile_to_length(whale_h[:, None], n)[:, 0] * 0.45
    lfe = one_pole_lowpass(0.5 * (deep[:, 0] + deep[:, 1]), 110.0) * 0.9
    bl = 0.72 * surr[:, 0] + 0.15 * creak
    br = 0.72 * surr[:, 1] + 0.15 * bub
    sl = 0.55 * deep[:, 0] + 0.45 * surr[:, 0]
    sr = 0.55 * deep[:, 1] + 0.45 * surr[:, 1]
    tfl = 0.80 * surf[:, 0]
    tfr = 0.80 * surf[:, 1]
    tbl = 0.65 * np.roll(surf[:, 0], SR * 2)
    tbr = 0.65 * np.roll(surf[:, 1], SR * 2)

    bed = np.stack([fl, fr, fc, lfe, bl, br, sl, sr, tfl, tfr, tbl, tbr], axis=1).astype(np.float32)
    bed = normalize_rms(bed, -20.0, peak_limit_db=-1.0)
    pcm16 = np.clip(bed * 32767.0, -32768, 32767).astype("<i2")
    data_bytes = pcm16.tobytes()

    # Speaker labels matching ITU-R BS.2076 7.1.4 direct speakers
    speakers = [
        ("FL", "M+030", 30.0, 0.0),
        ("FR", "M-030", -30.0, 0.0),
        ("FC", "M+000", 0.0, 0.0),
        ("LFE", "LFE1", 0.0, -30.0),
        ("BL", "M+135", 135.0, 0.0),
        ("BR", "M-135", -135.0, 0.0),
        ("SL", "M+090", 90.0, 0.0),
        ("SR", "M-090", -90.0, 0.0),
        ("TFL", "U+045", 45.0, 45.0),
        ("TFR", "U-045", -45.0, 45.0),
        ("TBL", "U+135", 135.0, 45.0),
        ("TBR", "U-135", -135.0, 45.0),
    ]

    # Build chna chunk (ITU-R BS.2076-2)
    num_tracks = len(speakers)
    num_uids = len(speakers)
    chna_entries = bytearray()
    for idx in range(num_tracks):
        track_idx = idx + 1
        uid = f"ATU_{track_idx:08X}".encode("ascii").ljust(12, b"\x00")
        track_ref = f"AT_000100{idx + 1:02x}_01".encode("ascii").ljust(14, b"\x00")
        pack_ref = "AP_00010001".encode("ascii").ljust(11, b"\x00")
        chna_entries += struct.pack("<H", track_idx) + uid + track_ref + pack_ref + b"\x00"
    chna_payload = struct.pack("<HH", num_tracks, num_uids) + bytes(chna_entries)

    # Build axml chunk (ITU-R BS.2076-2 ADM XML)
    dur_str = f"00:00:{int(duration_s):02d}.{int((duration_s % 1) * 100000):05d}"
    cf_xml = []
    bf_xml = []
    af_refs = []
    tu_xml = []
    for idx, (label, spk, az, el) in enumerate(speakers):
        n1 = idx + 1
        cf_xml.append(
            f'      <audioChannelFormat audioChannelFormatID="AC_000100{n1:02x}" '
            f'audioChannelFormatName="RoomCentric_{label}" typeLabel="0001" typeDefinition="DirectSpeakers">\n'
            f'        <audioBlockFormat audioBlockFormatID="AB_000100{n1:02x}_00000001" rtime="00:00:00.00000" duration="{dur_str}">\n'
            f'          <speakerLabel>{spk}</speakerLabel>\n'
            f'          <position coordinate="azimuth">{az:.1f}</position>\n'
            f'          <position coordinate="elevation">{el:.1f}</position>\n'
            f'          <position coordinate="distance">1.0</position>\n'
            f'        </audioBlockFormat>\n'
            f'      </audioChannelFormat>'
        )
        bf_xml.append(f'        <audioChannelFormatIDRef>AC_000100{n1:02x}</audioChannelFormatIDRef>')
        af_refs.append(f'        <audioTrackUIDRef>ATU_{n1:08X}</audioTrackUIDRef>')
        tu_xml.append(
            f'      <audioTrackUID UID="ATU_{n1:08X}" sampleRate="{SR}" bitDepth="16">\n'
            f'        <audioChannelFormatIDRef>AC_000100{n1:02x}</audioChannelFormatIDRef>\n'
            f'        <audioPackFormatIDRef>AP_00010001</audioPackFormatIDRef>\n'
            f'      </audioTrackUID>'
        )

    axml_str = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<ebuCoreMain xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns="urn:ebu:metadata-schema:ebuCore_2016">\n'
        '  <coreMetadata>\n'
        '    <format>\n'
        '      <audioFormatExtended version="ITU-R_BS.2076-2">\n'
        '        <audioProgramme audioProgrammeID="APR_1001" audioProgrammeName="AbyssalGarden_Atmos_7_1_4">\n'
        '          <audioContentIDRef>ACO_1001</audioContentIDRef>\n'
        '        </audioProgramme>\n'
        '        <audioContent audioContentID="ACO_1001" audioContentName="Ocean_Ambience_7_1_4">\n'
        '          <audioObjectIDRef>AO_1001</audioObjectIDRef>\n'
        '        </audioContent>\n'
        '        <audioObject audioObjectID="AO_1001" audioObjectName="AbyssalGarden_7_1_4_Bed" start="00:00:00.00000" duration="' + dur_str + '">\n'
        '          <audioPackFormatIDRef>AP_00010001</audioPackFormatIDRef>\n'
        + "\n".join(af_refs) + "\n"
        '        </audioObject>\n'
        '        <audioPackFormat audioPackFormatID="AP_00010001" audioPackFormatName="7.1.4_Atmos_Bed" typeLabel="0001" typeDefinition="DirectSpeakers">\n'
        + "\n".join(bf_xml) + "\n"
        '        </audioPackFormat>\n'
        + "\n".join(cf_xml) + "\n"
        + "\n".join(tu_xml) + "\n"
        '      </audioFormatExtended>\n'
        '    </format>\n'
        '  </coreMetadata>\n'
        '</ebuCoreMain>\n'
    )
    axml_payload = axml_str.encode("utf-8")

    # Standard RIFF WAVE with fmt, data, chna, axml (all <= 4 GB)
    num_ch = 12
    bits = 16
    block_align = num_ch * (bits // 8)
    byte_rate = SR * block_align
    fmt_payload = struct.pack("<HHIIHH", 1, num_ch, SR, byte_rate, block_align, bits)

    def chunk(cid: bytes, payload: bytes) -> bytes:
        pad = b"\x00" if len(payload) % 2 else b""
        return cid + struct.pack("<I", len(payload)) + payload + pad

    body = b"WAVE" + chunk(b"fmt ", fmt_payload) + chunk(b"data", data_bytes) + chunk(b"chna", chna_payload) + chunk(b"axml", axml_payload)
    out_wav.parent.mkdir(parents=True, exist_ok=True)
    out_wav.write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build Abyssal Garden Quest 3 Spatial Atmos ocean assets")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=Path("android/app/src/main/assets/audio"),
        help="Destination assets/audio directory",
    )
    parser.add_argument(
        "--export-adm",
        type=Path,
        default=None,
        help="Optional path to export an ITU-R BS.2076 12-channel 7.1.4 ADM BWF master WAV",
    )
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=None,
        help="Optional directory to cache downloaded raw recordings",
    )
    args = parser.parse_args()

    stems_dir = args.out_dir / "stems"
    stems_dir.mkdir(parents=True, exist_ok=True)
    cache_ctx = None
    if args.cache_dir is not None:
        args.cache_dir.mkdir(parents=True, exist_ok=True)
        raw_dir = args.cache_dir
    else:
        cache_ctx = tempfile.TemporaryDirectory(prefix="abyssal_raw_audio_")
        raw_dir = Path(cache_ctx.name)

    processed: Dict[str, np.ndarray] = {}
    try:
        for spec in STEM_SOURCES:
            name = spec["name"]
            ext = Path(spec["urls"][0]).suffix or ".bin"
            raw_path = raw_dir / f"{name}{ext}"
            if not raw_path.exists():
                last_err = None
                for url in spec["urls"]:
                    print(f"[download] {name} <- {url}")
                    try:
                        ext = Path(url).suffix or ".bin"
                        raw_path = raw_dir / f"{name}{ext}"
                        download(url, raw_path)
                        last_err = None
                        break
                    except Exception as exc:
                        last_err = exc
                        print(f"  [warn] failed: {exc}")
                if last_err is not None:
                    raise RuntimeError(f"All URLs failed for {name}: {last_err}")

            dur = probe_duration(raw_path)
            start_s = spec["start_s"]
            if dur > 0 and start_s + spec["duration_s"] > dur:
                start_s = max(0.0, dur - spec["duration_s"] - 1.0)
            if dur > 0 and spec["duration_s"] > dur:
                target_dur = dur
            else:
                target_dur = spec["duration_s"]

            pcm = decode_to_f32(raw_path, spec["channels"], start_s, target_dur, spec["filter"])
            rms = float(np.sqrt(np.mean(pcm * pcm) + 1e-12))
            if rms < 1e-5:
                print(f"  [warn] {name} low RMS at {start_s}s ({rms:.6f}), retrying from 0s")
                pcm = decode_to_f32(raw_path, spec["channels"], 0.0, target_dur, spec["filter"])
                rms = float(np.sqrt(np.mean(pcm * pcm) + 1e-12))
            if rms < 1e-5:
                raise RuntimeError(f"Stem {name} appears silent (RMS={rms})")

            if spec["loop"]:
                pcm = make_seamless_loop(pcm, spec["fade_s"])
            else:
                pcm = apply_oneshot_fades(pcm, spec["fade_s"])

            pcm = normalize_rms(pcm, spec["target_rms_db"])
            out_ogg = stems_dir / f"{name}.ogg"
            encode_ogg(pcm, out_ogg, spec["bitrate"])
            out_rms_db = 20.0 * np.log10(float(np.sqrt(np.mean(pcm * pcm) + 1e-12)))
            print(f"[stem] {out_ogg} ({pcm.shape[0] / SR:.2f}s, {spec['channels']}ch, RMS={out_rms_db:.1f} dBFS, {out_ogg.stat().st_size // 1024} KB)")
            processed[name] = pcm

        ddp_mp4 = args.out_dir / "abyssal_ocean_ddp.mp4"
        build_ddp_51(processed, ddp_mp4, duration_s=30.0)
        print(f"[ddp ] {ddp_mp4} ({ddp_mp4.stat().st_size // 1024} KB)")

        if args.export_adm is not None:
            build_adm_bwf_714(processed, args.export_adm, duration_s=20.0)
            print(f"[adm ] {args.export_adm} ({args.export_adm.stat().st_size // 1024} KB)")
    finally:
        if cache_ctx is not None:
            cache_ctx.cleanup()

    return 0


if __name__ == "__main__":
    sys.exit(main())
