// Host test for the pack2 voices (STRINGS, GIVE).
// Build: g++ -O2 -std=c++14 -I. test/voices/test_pack2.cc stmlib/dsp/units.cc -o build/test/test_pack2.exe
// Checks: the TIMBRE x COLOR grid (finite, peak, fundamental), the stock sound with x = the defaults against a
// fingerprint of the previous (two-parameter) voice, and a slow sweep of each extra x0..x6 at three notes
// (finite, peak < 1.6, DC added by the sweep, clicks: the largest sample step while the extra moves, against
// 4 s renders with it held at 0, 0.25 .. 1).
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

static void Run(Voice& v, const char* name, const float* defs) {
  std::vector<float> wl, wr;
  const int notes[4] = {36, 48, 60, 72};
  const float vals[3] = {0.f, 0.5f, 1.f};
  bool finite = true;
  double gpeak_lo = 1e9, gpeak_hi = 0, worst_err = 0;
  for (int ti = 0; ti < 3; ++ti) for (int ci = 0; ci < 3; ++ci) for (int ni = 0; ni < 4; ++ni) {
    v.Init();
    VoiceParameters p; p.note = (float)notes[ni]; p.timbre = vals[ti]; p.color = vals[ci];
    p.accent = 0.5f; p.trigger = true; p.gate = true; p.x = defs;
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

// ---- the stock sound (x = defaults) against the previous voice: fingerprint recorded from the HEAD version
// (commit 8b65246) of strings.h / give.h; exact sample-by-sample comparison: 0 difference (see the report).
static void Fingerprint(Voice& v, const float* x, double* e, double* w) {
  *e = 0; *w = 0;
  const int notes[3] = {36, 60, 84};
  for (int ni = 0; ni < 3; ++ni) for (int ti = 0; ti < 3; ++ti) for (int ci = 0; ci < 3; ++ci) {
    v.Init();
    VoiceParameters p; p.note = (float)notes[ni]; p.timbre = ti * 0.5f; p.color = ci * 0.5f;
    p.accent = 0.5f; p.trigger = true; p.gate = true; p.x = x;
    float l[32], r[32];
    long k = 0;
    for (int b = 0; b < 750; ++b) {
      if (b == 400) { p.trigger = true; p.accent = 0.9f; }
      v.Render(p, l, r, 32); p.trigger = false;
      for (int i = 0; i < 32; ++i, ++k) { *e += (double)l[i] * l[i] + (double)r[i] * r[i]; *w += (double)(k % 97) * (l[i] - 0.5 * r[i]); }
    }
  }
}
static void CheckDefaults(Voice& v, const float* defs, const char* name, double e0, double w0) {
  double e, w; Fingerprint(v, defs, &e, &w);
  char n[64]; snprintf(n, sizeof n, "%s defaults = previous voice", name);
  bool ok = fabs(e - e0) <= 1e-6 * e0 && fabs(w - w0) <= 1e-4 * (fabs(w0) + 1000.0);
  Check(ok, n, "energy rel. error %.2g, weighted-sum error %.3g", fabs(e - e0) / e0, fabs(w - w0));
}

// ---- slow sweep of one extra. ctx: the other extras (NAN = default). Retriggered every 0.5 s.
static void Render(Voice& v, float note, float timbre, float color, const float* defs, const float* ctx, int k,
                   float x_from, float x_to, int frames, std::vector<float>& L, std::vector<float>& R) {
  float x[kNumVoiceExtras];
  for (int i = 0; i < kNumVoiceExtras; ++i) x[i] = isnan(ctx[i]) ? defs[i] : ctx[i];
  VoiceParameters p; p.note = note; p.timbre = timbre; p.color = color; p.accent = 0.5f; p.x = x;
  L.assign(frames, 0.f); R.assign(frames, 0.f);
  v.Init();
  for (int pos = 0; pos + 32 <= frames; pos += 32) {
    float u = (float)pos / (float)frames;                 // 0 .. 1 over the render: up, then down
    float tri = u < 0.5f ? 2.f * u : 2.f - 2.f * u;
    x[k] = x_from + (x_to - x_from) * tri;
    p.trigger = (pos % 24000) == 0; p.gate = (pos % 24000) < 12000;
    v.Render(p, &L[pos], &R[pos], 32);
  }
}
static double MaxStep(const std::vector<float>& L, const std::vector<float>& R, size_t from) {
  double m = 0;
  for (size_t i = from + 1; i < L.size(); ++i) m = fmax(m, fmax(fabs(L[i] - L[i - 1]), fabs(R[i] - R[i - 1])));
  return m;
}
static void Sweep(Voice& v, const char* name, const float* defs, int k, const char* xname, bool stepped,
                  float timbre, float color, const float* ctx) {
  const float notes[3] = {36, 60, 84};
  bool finite = true; double peak = 0, dcmax = 0, sdc = 0, ratio = 0;
  std::vector<float> L, R, SL, SR;
  for (int ni = 0; ni < 3; ++ni) {
    Render(v, notes[ni], timbre, color, defs, ctx, k, 0.f, 1.f, 48000 * 4, L, R);
    double sl = 0, sr = 0;
    for (size_t i = 0; i < L.size(); ++i) {
      if (!isfinite(L[i]) || !isfinite(R[i])) finite = false;
      peak = fmax(peak, fmax(fabs(L[i]), fabs(R[i])));
      sl += L[i]; sr += R[i];
    }
    double dc = fmax(fabs(sl), fabs(sr)) / L.size();
    dcmax = fmax(dcmax, dc);
    double sweep_step = MaxStep(L, R, 2000);
    double hold_step = 0, dc_hold = 0;
    for (int h = 0; h <= 4; ++h) {
      float xv = h / 4.0f;
      Render(v, notes[ni], timbre, color, defs, ctx, k, xv, xv, 48000 * 4, SL, SR);
      hold_step = fmax(hold_step, MaxStep(SL, SR, 2000));
      double hl = 0, hr = 0;
      for (size_t i = 0; i < SL.size(); ++i) { hl += SL[i]; hr += SR[i]; }
      dc_hold = fmax(dc_hold, fmax(fabs(hl), fabs(hr)) / SL.size());
    }
    sdc = fmax(sdc, dc - dc_hold);
    ratio = fmax(ratio, sweep_step / (hold_step + 1e-3));
    if (ni == 1) {
      char path[100]; snprintf(path, sizeof path, "build/test/pack2_%s_sweep_x%d.wav", name, k);
      WriteWav(path, L, R);
    }
  }
  char n[80];
  snprintf(n, sizeof n, "%s sweep x%d %s", name, k, xname);
  const double lim = stepped ? 2.0 : 1.3;
  // DC: the sweep may not add more than 0.02 to the DC of the same sound with the extra held (GIVE's
  // through-zero FM has DC of its own, up to ~0.35 at full FM, in the previous voice too).
  bool ok = finite && peak < 1.6 && sdc < 0.02 && ratio < lim;
  char buf[160];
  snprintf(buf, sizeof buf, "%s peak %.3f, DC %.4f (added %.4f), click ratio %.2f (limit %.1f)", finite ? "finite," : "NaN/Inf!",
           peak, dcmax, sdc, ratio, lim);
  printf("%s %s %s\n", ok ? "PASS" : "FAIL", n, buf);
  if (!ok) ++fails;
}

int main() {
  static Strings s; static Give g;
  Run(s, "strings", kStringsDefaults); Run(g, "give", kGiveDefaults);
  CheckDefaults(s, kStringsDefaults, "strings", 113833.1513, -11013.37201);
  CheckDefaults(g, kGiveDefaults, "give", 668236.4919, 602292.3169);
  const float D = NAN;
  {
    const char* nm[7] = {"OCTAVE", "BRIGHT", "VIBRATO", "VIB RATE", "BOW", "SHELF", "ENS RATE"};
    for (int k = 0; k < 7; ++k) {
      float ctx[7] = {D, D, D, D, D, D, D};
      if (k == 3) ctx[2] = 1.0f;                 // rate needs depth
      Sweep(s, "strings", kStringsDefaults, k, nm[k], false, 0.5f, 0.7f, ctx);
      if (k == 0 || k == 5) Sweep(s, "strings", kStringsDefaults, k, nm[k], false, 0.0f, 1.0f, ctx);  // dark + full ensemble
    }
  }
  {
    const char* nm[7] = {"FM ENV DECAY", "FM ENV AMOUNT", "FM RATIO", "PWM RATE", "PWM DEPTH", "SQUARE SUBS", "DRIFT"};
    for (int k = 0; k < 7; ++k) {
      float ctx[7] = {D, D, D, D, D, D, D};
      // tri + PWM and pulse + PWM, with some FM
      Sweep(g, "give", kGiveDefaults, k, nm[k], k == 2, 0.5f, 0.1f, ctx);
      Sweep(g, "give", kGiveDefaults, k, nm[k], k == 2, 0.5f, 0.95f, ctx);
    }
    float ctx[7] = {D, D, D, D, D, 1.0f, D};      // all subs in, full FM, any ratio
    Sweep(g, "give", kGiveDefaults, 2, "FM RATIO (subs in, FM 1)", true, 1.0f, 0.95f, ctx);
  }
  printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
  return fails != 0;
}
