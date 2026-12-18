// Host test for the pack-1 voices (TRIO, PHASE, LOFI, SUPERSAW).
// Build: g++ -O2 -std=c++14 -I. test/voices/test_pack1.cc stmlib/dsp/units.cc -o build/test/test_pack1.exe
// For every voice: notes 36/48/60/72 x (timbre, color) in {0, 0.5, 1}^2, 1 s each -> build/test/pack1_<voice>.wav
// (stereo, 9 combos x 4 notes in order: note outer, timbre, color). Checks: finite, peak 0.3..1.5,
// fundamental by autocorrelation (1%) where the voice's waveform is exactly periodic at the note period.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "monsoon/dsp/voices/trio.h"
#include "monsoon/dsp/voices/phase.h"
#include "monsoon/dsp/voices/lofi.h"
#include "monsoon/dsp/voices/supersaw.h"
#include "test/wav.h"

using namespace monsoon;

static int g_fail = 0, g_pass = 0;
static void Report(bool ok, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void Report(bool ok, const char* fmt, ...) {
  char buf[256];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
  printf("%s %s\n", ok ? "PASS" : "FAIL", buf);
  if (ok) ++g_pass; else ++g_fail;
}

// period (samples, fractional) of x by normalised autocorrelation in [0.8 P, 1.2 P]
static double EstimatePeriod(const float* x, int n, double P) {
  int lo = int(P * 0.8), hi = int(P * 1.2) + 1;
  std::vector<double> r(hi + 2, 0.0);
  int len = n - hi - 2;
  double e0 = 0;
  for (int i = 0; i < len; ++i) e0 += double(x[i]) * x[i];
  for (int lag = lo - 1; lag <= hi + 1; ++lag) {
    double s = 0, e1 = 0;
    for (int i = 0; i < len; ++i) { s += double(x[i]) * x[i + lag]; e1 += double(x[i + lag]) * x[i + lag]; }
    r[lag] = s / sqrt(e0 * e1 + 1e-30);
  }
  int best = lo;
  for (int lag = lo; lag <= hi; ++lag) if (r[lag] > r[best]) best = lag;
  double a = r[best - 1], b = r[best], c = r[best + 1];
  double den = a - 2 * b + c;
  double off = den != 0 ? 0.5 * (a - c) / den : 0;
  return best + off;
}

template <class V>
static void RunVoice(const char* name, bool (*exact)(float, float)) {
  V* v = new V();
  const int notes[4] = {36, 48, 60, 72};
  const float vals[3] = {0.0f, 0.5f, 1.0f};
  std::vector<float> L, R;
  bool finite_ok = true;
  float peak_min = 1e9f, peak_max = 0;
  for (int ni = 0; ni < 4; ++ni)
    for (int ti = 0; ti < 3; ++ti)
      for (int ci = 0; ci < 3; ++ci) {
        float t = vals[ti], c = vals[ci];
        v->Init();
        std::vector<float> l(48000), r(48000);
        for (int b = 0; b < 48000 / 32; ++b) {
          VoiceParameters p;
          p.note = float(notes[ni]); p.timbre = t; p.color = c; p.accent = 0.5f; p.trigger = (b == 0);
          v->Render(p, &l[b * 32], &r[b * 32], 32);
        }
        float pk = 0;
        bool fin = true;
        for (int i = 0; i < 48000; ++i) {
          if (!isfinite(l[i]) || !isfinite(r[i])) fin = false;
          pk = fmaxf(pk, fmaxf(fabsf(l[i]), fabsf(r[i])));
        }
        if (!fin) finite_ok = false;
        peak_min = fminf(peak_min, pk); peak_max = fmaxf(peak_max, pk);
        char tag[96];
        snprintf(tag, sizeof tag, "%s note %d timbre %.1f color %.1f", name, notes[ni], t, c);
        if (fin) Report(pk >= 0.3f && pk <= 1.5f, "%s peak %.2f", tag, pk);
        if (fin && exact(t, c)) {
          double P = 48000.0 / (440.0 * pow(2.0, (notes[ni] - 69) / 12.0));
          double est = EstimatePeriod(&l[12000], 24000, P);
          double err = fabs(est - P) / P;
          Report(err <= 0.01, "%s fundamental period %.2f vs %.2f (%.2f%%)", tag, est, P, err * 100);
        }
        L.insert(L.end(), l.begin(), l.end());
        R.insert(R.end(), r.begin(), r.end());
      }
  Report(finite_ok, "%s no NaN/inf (peak range %.2f..%.2f)", name, peak_min, peak_max);
  char path[128];
  snprintf(path, sizeof path, "build/test/pack1_%s.wav", name);
  WriteWav(path, L, R);
  printf("  wrote %s (sizeof voice %zu bytes)\n", path, sizeof(V));
  delete v;
}

int main() {
  RunVoice<TrioVoice>("trio", [](float, float c) { return c == 0.0f; });
  RunVoice<PhaseVoice>("phase", [](float, float) { return true; });
  RunVoice<LofiVoice>("lofi", [](float t, float c) { return c == 0.0f && t < 0.9f; });
  RunVoice<SupersawVoice>("supersaw", [](float t, float) { return t == 0.0f; });
  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
