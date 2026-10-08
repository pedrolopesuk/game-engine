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
