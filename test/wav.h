// Host test helper: write a stereo float buffer as a 16-bit WAV.
#ifndef MONSOON_TEST_WAV_H_
#define MONSOON_TEST_WAV_H_
#include <stdio.h>
#include <stdint.h>
#include <vector>
#include <algorithm>
inline void WriteWav(const char* path, const std::vector<float>& l, const std::vector<float>& r, int rate = 48000) {
  FILE* f = fopen(path, "wb");
  if (!f) return;
  uint32_t n = (uint32_t)l.size(), data = n * 4, riff = 36 + data;
  uint16_t fmt = 1, ch = 2, bits = 16, align = 4; uint32_t sr = rate, br = rate * 4, fs = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
  fwrite(&fs, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f);
  fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
  fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
  for (uint32_t i = 0; i < n; ++i) {
    int16_t s[2] = { (int16_t)(std::max(-1.f, std::min(1.f, l[i])) * 32767.f),
                     (int16_t)(std::max(-1.f, std::min(1.f, r[i])) * 32767.f) };
    fwrite(s, 2, 2, f);
  }
  fclose(f);
}
#endif
