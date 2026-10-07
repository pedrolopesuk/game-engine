#!/usr/bin/env python3
"""Generate deterministic original PCM16 mono sounds for the FPS starter project."""

import math
import random
import struct
import wave
from pathlib import Path


RATE = 48_000
OUTPUT = Path(__file__).resolve().parents[1] / "projects/fps-sandbox/assets/audio"


def write_wave(name: str, samples: list[float]) -> None:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    path = OUTPUT / name
    pcm = bytearray()
    for sample in samples:
        value = max(-1.0, min(1.0, sample))
        pcm.extend(struct.pack("<h", round(value * 32767)))
    with wave.open(str(path), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(pcm)


def firing_feedback() -> list[float]:
    rng = random.Random(0xF05)
    count = int(RATE * 0.19)
    samples = []
    for index in range(count):
        time = index / RATE
        envelope = math.exp(-time * 28)
        noise = rng.uniform(-1, 1) * envelope * 0.58
        thump = math.sin(2 * math.pi * (92 - 210 * time) * time) * math.exp(-time * 19) * 0.48
        bright = math.sin(2 * math.pi * (1250 - 4100 * time) * time) * math.exp(-time * 34) * 0.16
        samples.append(noise + thump + bright)
    return samples


def looping_signal() -> list[float]:
    duration = 2.0
    count = int(RATE * duration)
    samples = []
    for index in range(count):
        time = index / RATE
        pulse = 0.82 + 0.18 * math.sin(2 * math.pi * 1.5 * time)
        hum = math.sin(2 * math.pi * 110 * time) * 0.28
        overtone = math.sin(2 * math.pi * 220 * time) * 0.10
        soft_tone = math.sin(2 * math.pi * 330 * time) * 0.055
        samples.append(pulse * (hum + overtone + soft_tone))
    return samples


if __name__ == "__main__":
    write_wave("rifle-shot.wav", firing_feedback())
    write_wave("signal-loop.wav", looping_signal())
