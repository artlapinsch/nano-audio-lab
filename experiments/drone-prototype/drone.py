"""Prototype drone engine with iPod nano 7G / NanoApps constraints:
11025 Hz, 16-bit stereo, seamless loop < 1 MiB (20 s = 882,000 bytes).
Seamlessness: every frequency and LFO is quantized to whole cycles per loop.
"""
import numpy as np, wave, sys

SR = 11025
L = 20.0                      # loop seconds
N = int(SR * L)
t = np.arange(N) / SR
NYQ = SR / 2 * 0.95
rng = np.random.default_rng(7)

def q(f):                     # quantize to whole cycles per loop
    return max(1, round(f * L)) / L

def lfo(cycles, phase=0.0):   # 0..1, whole cycles per loop
    return 0.5 + 0.5 * np.sin(2 * np.pi * cycles * t / L + phase)

def voice(f, shape, cutoff, phase=0.0):
    """Band-limited additive voice. shape: 0=sine .. 1=saw. cutoff: array Hz."""
    f = q(f)
    out = np.zeros(N)
    k = 1
    while k * f < NYQ and k < 160:
        amp = 1.0 if k == 1 else shape / k
        if amp > 1e-4:
            roll = 1.0 / (1.0 + (k * f / cutoff) ** 4)   # soft lowpass
            out += amp * roll * np.sin(2 * np.pi * k * f * t + phase * k)
        k += 1
    return out

def noise_band(lo, hi, gain_curve):
    """Circular (FFT) band-limited noise: loops seamlessly."""
    spec = np.fft.rfft(rng.standard_normal(N))
    fr = np.fft.rfftfreq(N, 1 / SR)
    spec *= ((fr > lo) & (fr < hi)) * np.exp(-((fr - (lo + hi) / 2) / ((hi - lo) / 2)) ** 2 * 0.5)
    n = np.fft.irfft(spec, N)
    return n / (np.abs(n).max() + 1e-9) * gain_curve

def notes_hz(root, semis):
    return [root * 2 ** (s / 12) for s in semis]

def render(root, semis, shape, cut_lo, cut_hi, cut_cycles, detune_hz, width,
           noise=0.0, noise_band_hz=(200, 2000), seed_phase=0.0):
    cutoff = cut_lo + (cut_hi - cut_lo) * lfo(cut_cycles, seed_phase)
    Lch = np.zeros(N); Rch = np.zeros(N)
    for i, f in enumerate(notes_hz(root, semis)):
        g = 1.0 / (1 + 0.35 * i)
        breathe = 0.75 + 0.25 * lfo(i + 1, i * 1.3)
        a = voice(f, shape, cutoff, phase=i * 0.7)
        b = voice(f + detune_hz * (1 + 0.3 * i), shape, cutoff, phase=i * 1.9)
        pan = width * (0.5 if i % 2 else -0.5)
        Lch += g * breathe * (a * (1 - pan) + b * (1 + pan)) / 2
        Rch += g * breathe * (a * (1 + pan) + b * (1 - pan)) / 2
    if noise > 0:
        nl = noise_band(*noise_band_hz, 0.6 + 0.4 * lfo(1))
        nr = noise_band(*noise_band_hz, 0.6 + 0.4 * lfo(1, np.pi))
        Lch += noise * nl * np.abs(Lch).max()
        Rch += noise * nr * np.abs(Rch).max()
    st = np.stack([Lch, Rch], 1)
    st = np.tanh(st / np.abs(st).max() * 1.2)      # gentle saturation
    return st / np.abs(st).max() * 0.89

def to_i16(x): return (np.clip(x, -1, 1) * 32767).astype('<i2')

def write_wav(path, st):
    with wave.open(path, 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes(to_i16(st).tobytes())

def preview(loop, reps=2, fade=2.0):
    x = np.concatenate([loop] * reps)
    fn = int(fade * SR); ramp = np.linspace(0, 1, fn)[:, None]
    x[:fn] *= ramp; x[-fn:] *= ramp[::-1]
    return x

PRESETS = {
    # name: kwargs
    "1 Tanpura D":   dict(root=73.42, semis=[0, 7, 12, 19], shape=0.8, cut_lo=500, cut_hi=2200, cut_cycles=1, detune_hz=0.35, width=0.6),
    "2 Dark Sub A":  dict(root=55.0,  semis=[0, 12, 7],     shape=0.35, cut_lo=180, cut_hi=700, cut_cycles=1, detune_hz=0.15, width=0.4, noise=0.12, noise_band_hz=(60, 400)),
    "3 Glass E":     dict(root=164.81, semis=[0, 7, 14, 15, 22], shape=0.15, cut_lo=1500, cut_hi=4500, cut_cycles=2, detune_hz=0.6, width=0.9),
    "4 Wind F":      dict(root=87.31, semis=[0, 7, 10, 17], shape=0.5, cut_lo=300, cut_hi=1200, cut_cycles=1, detune_hz=0.25, width=0.8, noise=0.45, noise_band_hz=(400, 3500)),
}

if __name__ == "__main__":
    out = sys.argv[1]
    loops = {}
    for name, kw in PRESETS.items():
        lp = render(**kw); loops[name] = lp
        write_wav(f"{out}/loops/{name} loop.wav", lp)          # device-format loop
        write_wav(f"{out}/{name}.wav", preview(lp, reps=2))   # 40 s preview
    # Auto-evolve demo: chord moves within D dorian, 2 s crossfades between loops
    chords = [[0, 7, 12, 19], [0, 5, 10, 17], [-2, 5, 12, 14], [0, 7, 10, 15]]
    base = PRESETS["1 Tanpura D"]
    segs = [render(**{**base, "semis": c, "seed_phase": i * 0.8}) for i, c in enumerate(chords)]
    xf = int(2.0 * SR); hold = int(12 * SR)
    outbuf = segs[0][:hold + xf].copy()
    for s in segs[1:]:
        piece = s[:hold + xf]
        r = np.linspace(0, 1, xf)[:, None]
        outbuf[-xf:] = outbuf[-xf:] * np.sqrt(1 - r) + piece[:xf] * np.sqrt(r)
        outbuf = np.concatenate([outbuf, piece[xf:]])
    write_wav(f"{out}/5 Auto-evolve D.wav", preview(outbuf, reps=1))
    print("ok")
