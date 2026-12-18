// Host test of the VA voices (MOOG, ACID, UNISON): renders, writes WAVs, checks sanity and pitch.
// g++ -O2 -std=c++14 -I. test/voices/test_va.cc stmlib/dsp/units.cc -o build/test/test_va.exe
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "monsoon/dsp/voices/moog.h"
#include "monsoon/dsp/voices/acid.h"
#include "monsoon/dsp/voices/unison.h"
#include "test/wav.h"

using namespace monsoon;

// Period estimate by normalised autocorrelation, parabolic peak, lags 0.7P .. 1.3P.
static double EstimateFreq(const std::vector<float>& x, double expected) {
  size_t n = x.size();
  double P = 48000.0 / expected;
  int lo = (int)(0.7 * P), hi = (int)(1.3 * P) + 1;
  std::vector<double> c(hi + 2, 0.0);
  for (int lag = lo - 1; lag <= hi + 1; ++lag) {
    double s = 0, e = 0;
    for (size_t i = 0; i + lag < n; ++i) { s += (double)x[i] * x[i + lag]; e += (double)x[i + lag] * x[i + lag]; }
    c[lag] = s / sqrt(e + 1e-12);
  }
  int best = lo;
  for (int lag = lo; lag <= hi; ++lag) if (c[lag] > c[best]) best = lag;
  double a = c[best - 1], b = c[best], d = c[best + 1];
  double den = a - 2 * b + d;
  double off = den != 0 ? 0.5 * (a - d) / den : 0.0;
  return 48000.0 / (best + off);
}

static int g_fail = 0;

static void Check(bool ok, const char* name, const char* fmt, ...) {
  (void)fmt;
  printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
  if (!ok) ++g_fail;
}

static void TestVoice(Voice* v, const char* name, bool unison) {
  const float levels[3] = { 0.0f, 0.5f, 1.0f };
  const int notes[4] = { 36, 48, 60, 72 };
  std::vector<float> wl, wr;
  int bad_nan = 0, bad_peak = 0, bad_freq = 0, runs = 0;
  float gmin = 1e9f, gmax = 0.0f;
  double worst = 0.0;
  for (int ti = 0; ti < 3; ++ti) for (int ci = 0; ci < 3; ++ci) for (int ni = 0; ni < 4; ++ni) {
    v->Init();
    std::vector<float> L(48000), R(48000);
    for (size_t pos = 0; pos < 48000; pos += kMaxBlockSize) {
      VoiceParameters p;
      p.note = (float)notes[ni]; p.timbre = levels[ti]; p.color = levels[ci];
      p.accent = 0.5f; p.trigger = (pos == 0);
      v->Render(p, &L[pos], &R[pos], 32 > 48000 - pos ? 48000 - pos : 32);
    }
    float peak = 0; bool nan = false;
    for (size_t i = 0; i < 48000; ++i) {
      if (!isfinite(L[i]) || !isfinite(R[i])) nan = true;
      peak = fmaxf(peak, fmaxf(fabsf(L[i]), fabsf(R[i])));
    }
    std::vector<float> mid(24000);
    for (size_t i = 0; i < 24000; ++i) mid[i] = 0.5f * (L[24000 + i] + R[24000 + i]);
    double expect = 440.0 * pow(2.0, (notes[ni] - 69) / 12.0);
    double f = EstimateFreq(mid, expect);
    // UNISON detunes up to +-spread cents; the others are within 14 cents (0.81 %) by design.
    double tol = 0.01;
    if (unison) tol += pow(2.0, levels[ti] * 50.0 / 1200.0) - 1.0;
    double err = fabs(f / expect - 1.0);
    if (err > worst) worst = err;
    ++runs;
    if (nan) ++bad_nan;
    if (peak < 0.3f || peak > 1.5f) ++bad_peak;
    if (err > tol) { ++bad_freq; printf("  freq: note %d t %.1f c %.1f -> %.2f Hz, expected %.2f (%.2f %%)\n", notes[ni], levels[ti], levels[ci], f, expect, err * 100); }
    gmin = fminf(gmin, peak); gmax = fmaxf(gmax, peak);
    wl.insert(wl.end(), L.begin(), L.end()); wr.insert(wr.end(), R.begin(), R.end());
  }
  char path[128];
  snprintf(path, sizeof(path), "build/test/va_%s.wav", name);
  WriteWav(path, wl, wr);
  char msg[128];
  snprintf(msg, sizeof(msg), "%s finite (%d renders)", name, runs); Check(bad_nan == 0, msg, "");
  snprintf(msg, sizeof(msg), "%s peak in 0.3..1.5 (min %.2f max %.2f)", name, gmin, gmax); Check(bad_peak == 0, msg, "");
  snprintf(msg, sizeof(msg), "%s fundamental (worst error %.2f %%)", name, worst * 100); Check(bad_freq == 0, msg, "");
}

int main() {
  MoogVoice moog; AcidVoice acid; UnisonVoice uni;
  TestVoice(&moog, "moog", false);
  TestVoice(&acid, "acid", false);
  TestVoice(&uni, "unison", true);
  printf(g_fail ? "RESULT: FAIL\n" : "RESULT: PASS\n");
  return g_fail ? 1 : 0;
}
