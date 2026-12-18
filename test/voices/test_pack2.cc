// Host test for the pack2 voices (STRINGS, GIVE).
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <vector>
#include "monsoon/dsp/voices/strings.h"
#include "monsoon/dsp/voices/give.h"
#include "test/wav.h"
using namespace monsoon;

static double Pitch(const std::vector<float>& x, double f0) {
  // autocorrelation over the last 0.5 s, lag window +-30 % of the expected period
  size_t N = 24000, start = x.size() - N - 4000;
  double T = 48000.0 / f0;
  int lo = (int)(T * 0.7), hi = (int)(T * 1.4) + 2;
  std::vector<double> r(hi + 2, 0.0);
  for (int lag = lo - 1; lag <= hi + 1; ++lag) {
    double a = 0, e1 = 0, e2 = 0;
    for (size_t i = start; i < start + N; ++i) {
      a += x[i] * x[i + lag]; e1 += x[i] * x[i]; e2 += x[i + lag] * x[i + lag];
    }
    r[lag] = a / sqrt(e1 * e2 + 1e-30);
  }
  int best = lo;
  for (int lag = lo; lag <= hi; ++lag) if (r[lag] > r[best]) best = lag;
  double y0 = r[best - 1], y1 = r[best], y2 = r[best + 1];
  double d = (y0 - 2 * y1 + y2);
  double off = d != 0 ? 0.5 * (y0 - y2) / d : 0;
  return 48000.0 / (best + off);
}

static int fails = 0;
static void Check(bool ok, const char* name, const char* fmt, double a, double b) {
  char buf[200]; snprintf(buf, sizeof buf, fmt, a, b);
  printf("%s %s %s\n", ok ? "PASS" : "FAIL", name, buf);
  if (!ok) ++fails;
}

static void Run(Voice& v, const char* name) {
  std::vector<float> wl, wr;
  const int notes[4] = {36, 48, 60, 72};
  const float vals[3] = {0.f, 0.5f, 1.f};
  bool finite = true;
  double gpeak_lo = 1e9, gpeak_hi = 0, worst_err = 0;
  for (int ti = 0; ti < 3; ++ti) for (int ci = 0; ci < 3; ++ci) for (int ni = 0; ni < 4; ++ni) {
    v.Init();
    VoiceParameters p; p.note = (float)notes[ni]; p.timbre = vals[ti]; p.color = vals[ci];
    p.accent = 0.5f; p.trigger = true;
    std::vector<float> l, r;
    float bl[32], br[32];
    for (int b = 0; b < 48000 / 32; ++b) {
      v.Render(p, bl, br, 32); p.trigger = false;
      for (int i = 0; i < 32; ++i) { l.push_back(bl[i]); r.push_back(br[i]); }
    }
    float pk = 0;
    for (size_t i = 0; i < l.size(); ++i) {
      if (!isfinite(l[i]) || !isfinite(r[i])) finite = false;
      pk = fmaxf(pk, fmaxf(fabsf(l[i]), fabsf(r[i])));
    }
    // peak over the settled second half
    float pk2 = 0; for (size_t i = l.size() / 2; i < l.size(); ++i) pk2 = fmaxf(pk2, fabsf(l[i]));
    gpeak_lo = fmin(gpeak_lo, pk2); gpeak_hi = fmax(gpeak_hi, pk);
    double f0 = 440.0 * pow(2.0, (notes[ni] - 69) / 12.0);
    double fm = Pitch(l, f0);
    double err = fabs(fm / f0 - 1.0);
    worst_err = fmax(worst_err, err);
    if (err > 0.01) printf("  pitch miss note %d t %.1f c %.1f: %.2f vs %.2f Hz\n", notes[ni], vals[ti], vals[ci], fm, f0);
    wl.insert(wl.end(), l.begin(), l.end()); wr.insert(wr.end(), r.begin(), r.end());
  }
  char path[100]; snprintf(path, sizeof path, "build/test/pack2_%s.wav", name);
  WriteWav(path, wl, wr);
  char n[64];
  snprintf(n, sizeof n, "%s finite", name); Check(finite, n, "%.0f %.0f", 0, 0);
  snprintf(n, sizeof n, "%s peak", name); Check(gpeak_lo >= 0.3 && gpeak_hi <= 1.5, n, "settled min %.3f, max %.3f", gpeak_lo, gpeak_hi);
  snprintf(n, sizeof n, "%s fundamental", name); Check(worst_err <= 0.01, n, "worst error %.4f (limit %.2f)", worst_err, 0.01);
}

int main() {
  static Strings s; static Give g;
  Run(s, "strings"); Run(g, "give");
  printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
  return fails != 0;
}
