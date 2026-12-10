# nano-audio-lab

Audio experiments for the iPod nano 7th generation, built on [NanoApps](https://github.com/nfzerox/NanoApps).

The synth core renders sound that repeats seamlessly, so it can play as a loop file or stream forever. On the iPod it streams through NanoApps' chained PCM backend. See [docs/AUDIO.md](docs/AUDIO.md).

## Contents

- `core/` shared C audio engine (oscillators, noise, filters, loop planning, WAV writing)
- `preview/` desktop tool that renders presets to WAV
- `docs/` how audio works on the device
- `experiments/` prototypes and sketches

## Build and listen

Needs a C compiler (Xcode Command Line Tools) and, for `make arm`, `arm-none-eabi-gcc`.

```sh
make test       # host tests: seamless loops, accuracy, levels
make preview    # render the drone presets to out/
make python     # render the Python prototype to out/python/ (needs numpy)
make seam       # check every loop in out/ for a click at the loop point
make arm        # compile core/ for the iPod and check it needs no libc
```

`make preview` writes `out/<preset>-loop.wav` (one loop, as the iPod would play it) and `out/<preset>-preview.wav` (three loops with fades, so you hear the loop point twice).

## How the drone core works

- `core/nal_drone.c` ports the prototype's sound. Each voice gets 9 single-cycle wavetables along its filter sweep, built once with the prototype's harmonic recipe. Per sample it blends the two nearest tables. That stays within 60 dB of the exact additive sound at a tiny fraction of the cost.
- Per-sample code is integer only, because the device build uses soft float.
- `core/nal_osc.h` steps every oscillator by exactly `cycles / frames` of a turn, so after one loop each one is back at its start phase, bit for bit.
- `core/nal_noise.c` makes band-limited noise loop: the white source repeats every loop, and the filters are run once around the loop first so their state at the end matches the start.
- Loops are 16 s at 11025 Hz or 8 s at 22050 Hz: 705,600 bytes, inside the 768 KiB budget.

## Apps built on this

- [nano-drone](https://github.com/artlapinsch/nano-drone): an ambient drone synth

## License

MIT. Parts are derived from NanoApps (MIT, copyright nfzerox, Merquice, Raphmatt).
