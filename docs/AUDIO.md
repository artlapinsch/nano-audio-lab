# Audio on the iPod nano 7G (NanoApps)

Notes from reading the NanoApps source at commit `40e92c8` (2026-12-06). Re-check when the pinned NanoApps version changes.

## The core limitation: no streaming

There is no API for writing PCM samples to the output in real time. The SDK (`sdk/hb_audio.c`, `sdk/hb_sdk.h`) can only hand the OS sound-effect player a WAV file to play:

- `hb_audio_play_wav(path, volume)` plays a WAV file, one shot.
- A four-step variant (`hb_audio_ctor`, `hb_audio_loadfile`, `hb_audio_setfields`, `hb_audio_play_now`) exists for finer control.
- The OS loader needs a big stack, so playback runs in a pthread with a 64 KB stack. That thread only gets CPU when the caller yields. A busy UI loop can starve it.
- One job at a time in the plain helper: a second call clobbers the sound in flight.

## How Entrain works around it (our model)

`apps/entrain` in NanoApps is a tone generator that already solves continuous sound. Its design, which our apps should copy:

1. Render a cycle-exact loop into memory (every oscillator and LFO completes a whole number of cycles, so the end joins the start with no click).
2. Write it as a WAV and play it as a loop until told otherwise.
3. For changes, render the next buffer in the background and swap it in at the join, using a short crossfade tail so a join timed to the UI tick never clicks.
4. Two slots: what plays now, and what plays next. Steady sound = one looping buffer. Evolving sound = a chain of chunks queued one ahead.
5. Live parameter tweaks wait about 400 ms for the gesture to settle before re-rendering. The old loop keeps playing meanwhile.
6. Rendered WAVs are cached on disk by a key, so replaying a preset is instant.

Platform split: `platform/audio.h` is the one interface, with `audio_device.c` for the iPod and `audio_host.c` / `audio_linux.c` for the desktop. The UI and engine compile unchanged on both.

## Budgets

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
