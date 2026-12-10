# Audio on the iPod nano 7G (NanoApps)

Notes from reading the NanoApps source at commit `40e92c8` (2026-12-06), corrected after testing on the device (2026-12-10). Re-check when the pinned NanoApps version changes.

## Streaming works (corrected 2026-12-10)

An earlier version of this file said the device cannot stream. That was wrong for `40e92c8`. The SDK's own helpers (`sdk/hb_audio.c`) only play WAV files, but Entrain's device backend (`apps/entrain/platform/audio_device.c`) streams:

- It renders PCM into RAM blocks of 28,224 frames (1.28 s at 22050 Hz) and hands them to the OS sound-effect player.
- Each descriptor has a NEXT pointer (offset `0x54`). When a voice finishes a block, the OS starts the next one from its own completion handler, so joins are sample exact.
- The app supplies a pull callback (`en_audio_start_stream`). The backend calls it from the UI tick, 250 ms of audio at a time, with three blocks in the ring.
- Fixed device rate: 22050 Hz, 16-bit stereo.

nano-drone uses this backend unchanged, with `nal_drone_stream()` as the pull. No loop files, no 1 MiB ceiling, no loop point.

### Measured on Art's iPod (2012, NanoApps 1.1.2), nano-drone milestone 2

| Preset | DSP load (render time / audio time) |
|---|---|
| Tanpura D | 8.4 % |
| Dark Sub A | 10.4 % |
| Glass E | 10.2 % |
| Wind F | 12 % |

- `nal_drone_prepare()` for Tanpura D took 1,081 ms. It runs on the UI thread, so the screen freezes for that long. It is mostly the measuring pass over one 8 s loop period. Milestone 3 fixed this (below).
- Right after unplugging from USB, the first drone showed about 80 % "DSP" and clicked once a second, then settled. DSP is wall-clock time, so the OS was busy with something else. Late UI ticks let the chain run dry, and every 1.28 s block restarted with a fade. To confirm: start a drone again a few minutes after unplugging.
- Entrain itself also clicks now and then on this device. Its backend notes a fallback (`g_duration_bad`) that costs "a faint click per join", which may be the cause.

### Milestone 3: live retune

Stream mode (`nal_drone_begin_stream()` plus `nal_drone_step()`) makes prepare cheap enough to run between UI ticks:

- A 60 s period instead of 8 s. Nothing loops in stream mode, so the period only sets LFO and detune cycle counts.
- The level is measured on every 48th frame, with exact strided phase. On the host this lands within 0.5 dB of the full pass for all four presets.
- Noise runs free. Its peak is estimated as 4.6 times its RMS after a short warm-up.
- Wavetables are built with half the work (odd symmetry) and reused from the playing drone when nothing about them changed.
- `core/nal_player.c` holds two drones. A change prepares the second one in slices, lines its phases up with the first (`nal_drone_sync()`), then crossfades over 1 s and swaps.

Measured on Art's iPod: DSP sits around 13 % and peaks near 16 % during a crossfade, when two drones render at once. Sliders stay responsive while a change prepares. No clicks during retunes.

## The file path (still true, now the fallback)

`hb_audio_play_wav(path, volume)` plays a WAV file one shot. The loader needs a 64 KB stack thread that only runs when the caller yields, and one job at a time. Entrain's older design rendered cycle-exact loops to WAV and swapped them at the join. `core/` still renders seamless loops (`nal_drone_render`, the preview tool), which is useful for the desktop and as a fallback.

Platform split: `platform/audio.h` is the one interface, with `audio_device.c` for the iPod and `audio_host.c` / `audio_linux.c` for the desktop.

## Budgets (file path)

These apply to WAV files and loop renders. Streaming has no file ceiling; its buffers are the backend's three 1.28 s blocks.


- Loader ceiling: 1 MiB per file.
- Entrain targets **786,432 bytes (768 KiB)** per buffer, leaving heap headroom. Use the same.
- Supported rates in Entrain: 11025, 22050, 44100 Hz. 16-bit stereo interleaved.
- Max loop length at 768 KiB, 16-bit stereo:
  - 11025 Hz: about 17.8 s
  - 22050 Hz: about 8.9 s
  - 44100 Hz: about 4.5 s
- Trade-off: lower rate = longer, darker loops (nothing above about 5 kHz at 11025). Higher rate = brighter but shorter loops. Drones work well at 11025 or 22050.
- Note: the Python prototype used 20 s at 11025 Hz (882 KB). That is over the 768 KiB target. Real presets should use 16 s or less at 11025.

## Seamless loop rules

- Quantize every frequency to `round(f * L) / L` for loop length `L` seconds.
- LFOs: whole cycles per loop.
- Noise: generate circularly (filter in the frequency domain over the whole buffer, or use a noise source whose state is periodic over the loop).
- Pointwise effects (saturation, gain) are safe. Anything with memory (IIR filters, delays, reverb) needs to be run twice around the loop, or pre-rolled, so its state at the end matches the start.

## Other inputs worth using

- `hb_accel.c`: accelerometer (tilt to morph).
- `hb_button.c`: volume up, volume down, play/pause, home. Polled, so apps do their own edge detection (see `apps/entrain/entrain.c`).
- `hb_media.c`: control the stock music player (pause it before playing our audio).
