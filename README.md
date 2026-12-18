# Monsoon-LNX

This is custom firmware for the **Jak Plugg Monsoon**, a 12HP variant of Mutable Instruments Clouds. It rebuilds
the module as a **stereo synth voice**:
- selectable voices (Plinky, VA, PD, supersaw, strings, …);
- a two-point AD envelope with curves;
- filter, sub, noise and glide;
- the two audio inputs mixed into the voice;
- delay and reverb on sends;
- presets, as in [MicroBraids-LNX](https://github.com/lunanane/MicroBraids-LNX).

Status: **design phase**. The design is in [docs/DESIGN.md](docs/DESIGN.md).

## Origin

- `clouds/`: the Monsoon firmware by Tom Burns. It is Clouds Parasites v2.01 adapted to Monsoon's separate
  blend controls: [boourns/eurorack](https://github.com/boourns/eurorack), branch `parasites`, commit
  48f833a. The first commit of this repo is that code unchanged.
- `stmlib/`: [mqtthiqs/stmlib](https://github.com/mqtthiqs/stmlib) at commit 8ab2aae.
- `stm_audio_bootloader/`: [pichenettes/stm-audio-bootloader](https://github.com/pichenettes/stm-audio-bootloader)
  at commit 6f20ead.
- Hardware: [jakplugg/Monsoon](https://github.com/jakplugg/Monsoon).

The code is MIT (Émilie Gillet; Matthias Puech, Parasites; Tom Burns, Monsoon). See README.eurorack.md.
"Mutable Instruments" is a registered trademark; this is not a Mutable Instruments product.

## Building (baseline)

```
make -f clouds/makefile TOOLCHAIN_PATH=<gcc-arm-none-eabi-10.3>/ PROJECT_CONFIGURATION="-Wno-error -Wno-narrowing"
```
