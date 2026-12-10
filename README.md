# nano-audio-lab

Audio experiments for the iPod nano 7th generation, built on [NanoApps](https://github.com/nfzerox/NanoApps).

The iPod nano cannot stream audio from homebrew apps. It can only play WAV files. So everything here works by rendering seamless loops and crossfading between them. See [docs/AUDIO.md](docs/AUDIO.md).

## Contents

- `core/` shared C audio engine (oscillators, noise, filters, loop planning, WAV writing)
- `preview/` desktop tool that renders presets to WAV
- `docs/` how audio works on the device
- `experiments/` prototypes and sketches

## Apps built on this

- [nano-drone](https://github.com/artlapinsch/nano-drone): an ambient drone synth

## License

MIT. Parts are derived from NanoApps (MIT, copyright nfzerox, Merquice, Raphmatt).
