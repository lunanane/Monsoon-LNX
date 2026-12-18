# Monsoon-LNX

This is custom firmware for the **Jak Plugg Monsoon**, a 12HP variant of Mutable Instruments Clouds. It rebuilds
the module as a **stereo synth voice**:
- 10 voices: Plinky, Moog, Acid, Unison, Trio, Phase, Supersaw, Strings, Give, Lofi;
- a two-point AD envelope on the faders, with curves, punch, the AMOD modes and 15 envelope shapes from
  [MicroBraids-LNX](https://github.com/lunanane/MicroBraids-LNX);
- a filter (ladder LP24, SVF LP12 / BP / HP, Plinky LPG), sub, noise, glide and a bipolar envelope depth;
- the two audio inputs mixed into the voice, pre-filter or post-VCA;
- one granular send, the CLOUD, true to the module's Clouds heritage: MOOD sweeps it from dark through a
  wide-open wash to shimmer and chaos; freeze on the feedback fader;
- 16 presets.

Status: **built, not yet tried on hardware.** The full design and the control map are in
[docs/DESIGN.md](docs/DESIGN.md).

## Quick reference

- **Large knobs:** TUNE = cutoff, IN LEVEL = resonance (needs the [IN LEVEL mod](docs/MOD_IN_LEVEL.md); without
  it, resonance is FREEZE + TUNE).
- **Faders:** attack, decay, cloud send, MOOD. **Small knobs:** sub, noise, glide, envelope depth.
- **Hold DISP / FREEZE + move a control:** the envelope / voice layer and the filter / cloud / input layer
  (grain size, density, feedback with freeze at the top, scatter).
- **Tap DISP / SAVE:** choose a voice, **FREEZE = OK**.
- **Hold DISP 1 s:** load a preset. **Hold SAVE 1 s:** save one. Same navigation, FREEZE = OK.
- **Hold FREEZE + tap DISP / SAVE:** choose the envelope, selected on FREEZE release.
- **Tap FREEZE:** manual trigger. **TRIG jack:** trigger. **FREEZE jack:** hold.
- **Hold DISP + SAVE 2 s:** calibration (V/OCT at 1 V and 3 V, IN LEVEL range).

## Building and installing

```
make -f monsoon/makefile TOOLCHAIN_PATH=<gcc-arm-none-eabi-10.3>/ PROJECT_CONFIGURATION="-Wno-error -Wno-narrowing" bin
python tools/qpsk_encode.py build/monsoon/monsoon.bin
```

Hold FREEZE while powering up, play `build/monsoon/monsoon.wav` into IN L. The encoder needs Python 3 and numpy.
Add `-DPROFILE_LOAD` for a build that shows the CPU load on LED 4.

## Origin

- `clouds/`: the Monsoon firmware by Tom Burns. It is Clouds Parasites v2.01 adapted to Monsoon's separate
  blend controls: [boourns/eurorack](https://github.com/boourns/eurorack), branch `parasites`, commit
  48f833a. The first commit of this repo is that code unchanged; the drivers, and the reverb the cloud's tail is built from, come from it.
- `stmlib/`: [mqtthiqs/stmlib](https://github.com/mqtthiqs/stmlib) at commit 8ab2aae.
- `stm_audio_bootloader/`: [pichenettes/stm-audio-bootloader](https://github.com/pichenettes/stm-audio-bootloader)
  at commit 6f20ead.
- `monsoon/dsp/env/`: from MicroBraids-LNX. `monsoon/dsp/voices/plinky*`: from tracker-ce-lnx-style (MIT,
  after mmalex's Plinky).
- The cloud's smoothness ideas: Mutable Instruments Beads (MIT), see `docs/research/granular_beads.md`.
- Hardware: [jakplugg/Monsoon](https://github.com/jakplugg/Monsoon).

The code is MIT (Émilie Gillet; Matthias Puech, Parasites; Tom Burns, Monsoon). See README.eurorack.md.
"Mutable Instruments" is a registered trademark; this is not a Mutable Instruments product.
