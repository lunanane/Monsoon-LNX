# Third-party code

## Plaits (Mutable Instruments)

`plaits/` holds the synthesis engines of Plaits 1.2, copyright 2016-2023 Emilie Gillet
(emilie.o.gillet@gmail.com), from https://github.com/pichenettes/eurorack, under the MIT licence. Each
file keeps its original copyright and licence header. `monsoon/dsp/voices/plaits_voice.cc` follows
`plaits/dsp/voice.cc` and is under the same terms.

Changes made for Monsoon-LNX (each is marked "Monsoon-LNX" in the file):
- `plaits/dsp/dsp.h`: the pitch reference uses 48000 Hz (the WM8731 runs at exactly 48 kHz here).
- `plaits/dsp/engine2/six_op_engine.*`: HARMONICS walks the 96 built-in patches (3 banks), and each FM
  voice unpacks only the patch it plays (2 patch slots instead of a 32-patch bank).
- `plaits/resources.cc` is renamed `plaits/plaits_resources.cc` (the build takes file names without
  their directory). `plaits/dsp/voice.*` (the Plaits voice: LPG, engine selection, user data) is not
  included; `plaits_voice.cc` takes its place.

## stmlib

`stmlib/` is Emilie Gillet's stmlib (MIT), the copy that came with the Clouds/Parasites code. These files
were brought up to the version in the eurorack repository for Plaits, additions only, so the existing
code renders bit-identically: `dsp/dsp.h`, `dsp/units.h`, `dsp/filter.h` (the existing approximation
constants kept as they were), `dsp/parameter_interpolator.h`, `dsp/hysteresis_quantizer.h`,
`utils/buffer_allocator.h`, and the new `dsp/limiter.h`, `dsp/polyblep.h`.

## MIT licence

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO
EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
USE OR OTHER DEALINGS IN THE SOFTWARE.
