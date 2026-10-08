#!/usr/bin/env python3
"""Trim/convert the CC0 weapon recordings into the engine's PCM16 mono WAV format.

Usage: python scripts/convert-weapon-audio.py <download-dir> [output-dir]

<download-dir> holds the upstream downloads listed in LICENSES.md ("Weapon audio"): the extracted
`ffl/Prepared SFX Library/AR-15/`, `assaultriflereload1_0.wav`, `clipload2.wav` and the Kenney
Impact Sounds `ki/Audio/` folder. Needs `pip install soundfile numpy` (development tool only).
"""

import os
import sys

import numpy as np
import soundfile as sf

S = sys.argv[1]
OUT = (
    sys.argv[2]
    if len(sys.argv) > 2
    else os.path.join(
        os.path.dirname(os.path.abspath(__file__)),
        "..",
        "projects/fps-sandbox/assets/third-party/weapon-audio",
    )
)
os.makedirs(OUT, exist_ok=True)


def load(path):
    data, rate = sf.read(os.path.join(S, path), dtype="float64")
    if data.ndim > 1:
        data = data.mean(axis=1)
    if rate == 96000:
        kernel = np.hanning(9)
        kernel /= kernel.sum()
        data = np.convolve(data, kernel, mode="same")[::2]
        rate = 48000
    return data, rate


def write(name, data, rate, start=0.0, end=None, peak=0.89, fade_in=0.002, fade_out=0.05):
    a = int(start * rate)
    b = len(data) if end is None else min(len(data), int(end * rate))
    clip = data[a:b].copy()
    clip -= clip.mean()
    fi = max(1, int(fade_in * rate))
    fo = max(1, int(fade_out * rate))
    clip[:fi] *= np.linspace(0, 1, fi)
    clip[-fo:] *= np.linspace(1, 0, fo) ** 2
    clip *= peak / max(1e-9, np.abs(clip).max())
    sf.write(os.path.join(OUT, name), clip, rate, subtype="PCM_16")
    print(name, rate, round(len(clip) / rate, 3))


ar, r = load("ffl/Prepared SFX Library/AR-15/D_32P.wav")
write("rifle-shot-01.wav", ar, r, 0.695, 1.55, fade_in=0.0005, fade_out=0.35)
write("rifle-shot-02.wav", ar, r, 5.640, 6.50, fade_in=0.0005, fade_out=0.35)

rl, r = load("assaultriflereload1_0.wav")
write("reload-mag-out.wav", rl, r, 0.10, 0.46, peak=0.7)
write("reload-mag-in.wav", rl, r, 1.00, 1.20, peak=0.75, fade_out=0.03)
write("reload-bolt.wav", rl, r, 1.18, 1.56, peak=0.8)
cl, r = load("clipload2.wav")
write("dry-fire.wav", cl, r, 0.04, 0.16, peak=0.6, fade_out=0.02)

kenney = {
    "impact-concrete": "impactMining",
    "impact-wood": "impactWood_light",
    "impact-metal": "impactMetal_medium",
    "impact-target": "impactPlate_light",
}
for name, source in kenney.items():
    for index in range(3):
        data, rate = load(f"ki/Audio/{source}_{index:03d}.ogg")
        write(f"{name}-0{index + 1}.wav", data, rate, peak=0.7, fade_out=0.03)
for index in range(3):
    data, rate = load(f"ki/Audio/impactMetal_light_{index:03d}.ogg")
    # Resampled up one third so a rifle-size brass case reads smaller and brighter.
    sped = np.interp(np.arange(0, len(data), 1.35), np.arange(len(data)), data)
    write(f"shell-casing-0{index + 1}.wav", sped, rate, peak=0.45, fade_out=0.03)


def layer(parts):
    """Mixes (source, delay seconds, gain) Kenney clips into one break/shatter (ADR 0047)."""
    loaded = [(load(f"ki/Audio/{source}.ogg"), delay, gain) for source, delay, gain in parts]
    rate = loaded[0][0][1]
    length = max(int(delay * rate) + len(data) for (data, _), delay, _ in loaded)
    mix = np.zeros(length)
    for (data, _), delay, gain in loaded:
        start = int(delay * rate)
        mix[start : start + len(data)] += data * gain
    return mix, rate


breaks = {
    "glass-break": [
        [("impactGlass_heavy_000", 0, 1), ("impactGlass_light_001", 0.05, 0.7),
         ("impactGlass_medium_003", 0.11, 0.5), ("impactGlass_light_004", 0.19, 0.35)],
        [("impactGlass_heavy_002", 0, 1), ("impactGlass_medium_000", 0.04, 0.6),
         ("impactGlass_light_002", 0.13, 0.45), ("impactGlass_light_000", 0.22, 0.3)],
        [("impactGlass_heavy_004", 0, 1), ("impactGlass_light_003", 0.06, 0.65),
         ("impactGlass_medium_002", 0.12, 0.45), ("impactGlass_light_001", 0.24, 0.3)],
    ],
    "wood-break": [
        [("impactWood_heavy_000", 0, 1), ("impactPlank_medium_001", 0.05, 0.7),
         ("impactWood_light_002", 0.13, 0.4)],
        [("impactWood_heavy_002", 0, 1), ("impactPlank_medium_003", 0.04, 0.7),
         ("impactWood_medium_001", 0.12, 0.45)],
        [("impactWood_heavy_004", 0, 1), ("impactPlank_medium_000", 0.06, 0.65),
         ("impactWood_light_004", 0.15, 0.4)],
    ],
    "concrete-break": [
        [("impactMining_000", 0, 1), ("impactPunch_heavy_001", 0.02, 0.8),
         ("impactMining_003", 0.09, 0.6)],
        [("impactMining_002", 0, 1), ("impactPunch_heavy_003", 0.03, 0.8),
         ("impactMining_004", 0.11, 0.55)],
        [("impactMining_001", 0, 1), ("impactPunch_heavy_000", 0.02, 0.75),
         ("impactMining_000", 0.1, 0.5)],
    ],
}
for name, variants in breaks.items():
    for index, parts in enumerate(variants):
        data, rate = layer(parts)
        write(f"{name}-0{index + 1}.wav", data, rate, peak=0.8, fade_out=0.06)
