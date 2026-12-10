# nano-audio-lab

General workspace for audio experiments on the iPod nano 7th generation, running homebrew via NanoApps (https://github.com/nfzerox/NanoApps). Standalone apps (first one: `nano-drone`) live in their own repos and reuse what is here.

## Owner and device

- Owner: Art (GitHub: artlapinsch). Repos are public, MIT licensed.
- Device: iPod nano 7G, PRODUCT(RED), model MD744, **2012 hardware, firmware 1.0.4**. Use `NanoApps-2012-Model.ipsw`, never the 2015 one.
- Host: Art's Mac mini. The iPod connects over Lightning USB. All device work (build, install, run) happens locally because NanoApps talks to the iPod over USB.

## Writing style for docs and commits

- No em dashes. Use commas, colons or full stops.
- Plain, short sentences.

## Layout

- `core/` shared C audio engine (oscillators, noise, filters, seamless loop planning, WAV writer). Pure C, no libm, no OS calls, so it builds for the device and for the desktop.
- `preview/` desktop tool that renders presets to WAV with the same core code, for listening without the iPod.
- `docs/AUDIO.md` what the device can and cannot do with audio. Read it before designing any sound feature.
- `experiments/` sketches. `experiments/drone-prototype/drone.py` is the Python prototype whose 4 presets and auto-evolve demo Art liked. Port its sound, not its code.

## Rules

- Read `docs/AUDIO.md` before touching audio code.
- Test on the desktop (preview tool or host build) before installing on the device.
- Installing or running a homebrew app on the iPod (`./start install <app>`, `./start run <harness>`) is fine without asking.
- Always ask Art first before: flashing any IPSW/firmware, running the disk repair, restoring the iPod, or anything that writes outside the `Apps`, `Data` and `Library` folders on the iPod disk.
- Never install the iOS port (iOSOniPodNano). It has bricked 2012 units.
- Keep `core/` free of NanoApps SDK includes. Device glue belongs in each app.
