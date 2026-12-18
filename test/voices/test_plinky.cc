// Host test of the Plinky voice and the Plinky LPG. Renders to build/test/plinky_*.wav and prints PASS / FAIL lines.
#include <math.h>
#include <stdio.h>
#include <vector>
#include "monsoon/dsp/voices/plinky.h"
#include "monsoon/dsp/plinky_lpg.h"
#include "test/wav.h"

using namespace monsoon;
static int g_fail = 0;
static void Check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_fail;
}

// Period (samples) of the strongest autocorrelation peak within 0.6 T .. 1.4 T, parabolic interpolation.
static float Period(const std::vector<float>& x, float t_expected) {
  const int N = 12000, start = 24000;
  int lo = (int)(0.6f * t_expected), hi = (int)(1.4f * t_expected) + 2;
  std::vector<double> ac(hi + 2, 0.0);
  for (int lag = lo - 1; lag <= hi + 1; ++lag) {
    double s = 0;
    for (int i = 0; i < N; ++i) s += (double)x[start + i] * x[start + i + lag];
    ac[lag] = s;
  }
  int best = lo;
  for (int lag = lo; lag <= hi; ++lag) if (ac[lag] > ac[best]) best = lag;
  double a = ac[best - 1], b = ac[best], c = ac[best + 1];
  double den = a - 2 * b + c;
  double d = den != 0 ? 0.5 * (a - c) / den : 0;
  return (float)(best + d);
}

int main() {
  const float fs = kSampleRate;
  const int notes[4] = { 36, 48, 60, 72 };
  const float timbres[5] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
  const float colors[3] = { 0.0f, 0.5f, 1.0f };
  int bad_finite = 0, bad_peak = 0, bad_f0 = 0, total = 0;
  float min_peak = 1e9f, max_peak = 0;
  float worst_err = 0;
  PlinkyVoice voice;
  for (int ni = 0; ni < 4; ++ni)
    for (int ti = 0; ti < 5; ++ti)
      for (int ci = 0; ci < 3; ++ci) {
        voice.Init();
        const int N = 48000;
        std::vector<float> L(N), R(N), M(N);
        VoiceParameters p;
        p.note = (float)notes[ni]; p.timbre = timbres[ti]; p.color = colors[ci]; p.accent = 0.5f; p.trigger = true;
        bool finite = true;
        float peak = 0;
        for (int i = 0; i < N; i += 32) {
          voice.Render(p, &L[i], &R[i], 32);
          p.trigger = false;
        }
        for (int i = 0; i < N; ++i) {
          if (!isfinite(L[i]) || !isfinite(R[i])) finite = false;
          M[i] = L[i] + R[i];
          if (i > 2000) peak = fmaxf(peak, fmaxf(fabsf(L[i]), fabsf(R[i])));
        }
        char name[128];
        snprintf(name, sizeof(name), "build/test/plinky_n%d_t%03d_c%03d.wav", notes[ni], (int)(timbres[ti] * 100), (int)(colors[ci] * 100));
        WriteWav(name, L, R);
        const float f_exp = 440.0f * powf(2.0f, (notes[ni] - 69) / 12.0f);
        const float per = Period(M, fs / f_exp);
        const float err = fabsf(per / (fs / f_exp) - 1.0f);
        ++total;
        if (!finite) { ++bad_finite; printf("  nonfinite %s\n", name); }
        if (!(peak >= 0.3f && peak <= 1.5f)) { ++bad_peak; printf("  peak %.3f %s\n", peak, name); }
        if (err > 0.01f) { ++bad_f0; printf("  f0 error %.2f%% %s\n", err * 100, name); }
        if (peak < min_peak) min_peak = peak;
        if (peak > max_peak) max_peak = peak;
        if (err > worst_err) worst_err = err;
      }
  printf("renders %d, peak range %.3f .. %.3f, worst f0 error %.3f%%\n", total, min_peak, max_peak, worst_err * 100);
  Check(bad_finite == 0, "voice: no NaN / inf");
  Check(bad_peak == 0, "voice: peak within 0.3 .. 1.5");
  Check(bad_f0 == 0, "voice: fundamental within 1%");

  // block size independence / odd sizes and a timbre sweep (no NaN, bounded)
  {
    PlinkyVoice v; v.Init();
    VoiceParameters p; p.note = 55; p.timbre = 0; p.color = 0.3f; p.accent = 0.5f; p.trigger = false;
    bool ok = true; float pk = 0;
    std::vector<float> L(48000 * 4), R(48000 * 4);
    size_t pos = 0; int sizes[5] = { 32, 7, 1, 19, 32 }, si = 0;
    while (pos + 32 <= L.size()) {
      size_t n = sizes[si++ % 5];
      p.timbre = (float)pos / (float)L.size();
      p.note = 40.0f + 30.0f * (float)pos / (float)L.size();
      v.Render(p, &L[pos], &R[pos], n);
      pos += n;
    }
    for (size_t i = 0; i < pos; ++i) { if (!isfinite(L[i]) || !isfinite(R[i])) ok = false; pk = fmaxf(pk, fmaxf(fabsf(L[i]), fabsf(R[i]))); }
    L.resize(pos); R.resize(pos);
    WriteWav("build/test/plinky_sweep_timbre.wav", L, R);
    printf("timbre/note sweep peak %.3f\n", pk);
    Check(ok && pk < 2.0f, "voice: timbre + pitch sweep finite and bounded");
  }

  // LPG sweep: saw 110 Hz (naive) through the LPG, cutoff 0 -> 1 over 4 s, resonance 0.5
  {
    PlinkyLpg lpg; lpg.Init();
    const int N = 48000 * 4;
    std::vector<float> L(N), R(N);
    float ph = 0; bool ok = true; float pk = 0;
    float rms_lo = 0, rms_hi = 0;
    for (int i = 0; i < N; i += 32) {
      float l[32], r[32];
      for (int j = 0; j < 32; ++j) { l[j] = r[j] = ph * 2 - 1; ph += 110.0f / fs; if (ph >= 1) ph -= 1; }
      lpg.Process((float)i / N, 0.5f, 0.0f, l, r, 32);
      for (int j = 0; j < 32; ++j) { L[i + j] = l[j]; R[i + j] = r[j]; }
    }
    for (int i = 0; i < N; ++i) {
      if (!isfinite(L[i]) || !isfinite(R[i])) ok = false;
      pk = fmaxf(pk, fabsf(L[i]));
      if (i > 0 && i < N / 8) rms_lo += (L[i] - L[i - 1]) * (L[i] - L[i - 1]);
      if (i > N - N / 8) rms_hi += (L[i] - L[i - 1]) * (L[i] - L[i - 1]);
    }
    WriteWav("build/test/plinky_lpg_sweep.wav", L, R);
    printf("LPG sweep peak %.3f, diff-rms (brightness) low %.4f high %.4f\n", pk, sqrtf(rms_lo / (N / 8)), sqrtf(rms_hi / (N / 8)));
    Check(ok && pk < 2.0f, "lpg: sweep finite and bounded");
    Check(rms_hi > 4.0f * rms_lo, "lpg: opens up with cutoff");
    // extremes: resonance 1, drive 1, cutoff jumps
    PlinkyLpg q; q.Init(); bool ok2 = true; float pk2 = 0;
    for (int b = 0; b < 3000; ++b) {
      float l[32], r[32];
      for (int j = 0; j < 32; ++j) { l[j] = r[j] = (((b * 32 + j) * 1103515245u) >> 16 & 1023) / 512.0f - 1.0f; }
      q.Process((b / 50) % 2 ? 0.1f : 1.0f, 1.0f, 1.0f, l, r, 32);
      for (int j = 0; j < 32; ++j) { if (!isfinite(l[j]) || !isfinite(r[j])) ok2 = false; pk2 = fmaxf(pk2, fabsf(l[j])); }
    }
    printf("LPG extreme peak %.3f\n", pk2);
    Check(ok2 && pk2 <= 1.01f, "lpg: res 1 / drive 1 / noise stable and bounded");
  }
  printf(g_fail ? "SOME TESTS FAILED\n" : "ALL PASS\n");
  return g_fail ? 1 : 0;
}
