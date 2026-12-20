// Host test of the VA voices (MOOG, ACID, UNISON): renders, writes WAVs, checks sanity and pitch,
// sweeps every extra parameter (x0..x6) and, with -DVA_OLD_DIR, compares the defaults against the
// previous voices (headers old_moog.h / old_acid.h / old_unison.h with the classes renamed
// OldMoogVoice / OldAcidVoice / OldUnisonVoice, see the voice task notes).
// g++ -O2 -std=c++14 -I. test/voices/test_va.cc stmlib/dsp/units.cc -o build/test/test_va.exe
// g++ -O2 -std=c++14 -I. -I<dir with old_*.h> -DVA_OLD test/voices/test_va.cc stmlib/dsp/units.cc
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "monsoon/dsp/voices/moog.h"
#include "monsoon/dsp/voices/acid.h"
#include "monsoon/dsp/voices/unison.h"
#ifdef VA_OLD
#include "old_moog.h"
#include "old_acid.h"
#include "old_unison.h"
#endif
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

static void Check(bool ok, const char* name) {
  printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
  if (!ok) ++g_fail;
}

static void TestVoice(Voice* v, const char* name, const float* defaults, bool unison) {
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
      p.accent = 0.5f; p.trigger = (pos == 0); p.gate = true; p.x = defaults;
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
  char msg[160];
  snprintf(msg, sizeof(msg), "%s finite (%d renders)", name, runs); Check(bad_nan == 0, msg);
  snprintf(msg, sizeof(msg), "%s peak in 0.3..1.5 (min %.2f max %.2f)", name, gmin, gmax); Check(bad_peak == 0, msg);
  snprintf(msg, sizeof(msg), "%s fundamental (worst error %.2f %%)", name, worst * 100); Check(bad_freq == 0, msg);
}

// Renders `frames` with extra k ramping from x_from to x_to (others at the defaults), timbre /
// color fixed, a trigger every 250 ms (accents vary). The first 64 samples after each trigger
// are left out of the click measure (note start, accent onset and phase reset belong there).
// Click measure: a control that steps per block (zipper) or jumps shows up at the block
// boundaries, where the parameters change. Natural edges of the waveforms (and coincident
// edges of detuned oscillators) land anywhere, so the boundary samples are compared with the
// others: the largest fifth difference, the 99th percentile of the first difference and the
// mean absolute second difference.
struct Stats { bool finite; float peak, dc, jb, jn, pb, pn, mb, mn; };

// `delay` (blocks) runs the same parameter path that much later (the twin render below).
static Stats Render(Voice* v, const float* base, int k, float x_from, float x_to, float note,
                    float timbre, float color, size_t frames, std::vector<float>* wl, std::vector<float>* wr,
                    int delay = 0, std::vector<float>* keep_l = NULL, std::vector<float>* keep_r = NULL) {
  float x[kNumVoiceExtras];
  for (int i = 0; i < kNumVoiceExtras; ++i) x[i] = base[i];
  v->Init();
  std::vector<float> L(frames), R(frames);
  std::vector<bool> skip(frames, false);
  int trig = 0;
  for (size_t pos = 0; pos < frames; pos += kMaxBlockSize) {
    size_t n = frames - pos < kMaxBlockSize ? frames - pos : kMaxBlockSize;
    float at = (float)pos - (float)(delay * (int)kMaxBlockSize);
    if (at < 0.0f) at = 0.0f;
    if (k >= 0) x[k] = x_from + (x_to - x_from) * at / (float)frames;
    VoiceParameters p;
    p.note = note; p.timbre = timbre; p.color = color;
    p.trigger = (pos % 12000) < kMaxBlockSize;
    if (p.trigger) { ++trig; for (size_t i = pos; i < pos + 64 && i < frames; ++i) skip[i] = true; }
    p.accent = (trig % 3 == 0) ? 1.0f : 0.5f;
    p.gate = (pos % 12000) < 6000;
    p.x = x;
    v->Render(p, &L[pos], &R[pos], n);
  }
  Stats s = { true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
  std::vector<float> vb, vn;
  double sl = 0, sr = 0, mb = 0, mn = 0;
  int nb = 0, nn = 0;
  for (size_t i = 0; i < frames; ++i) {
    if (!isfinite(L[i]) || !isfinite(R[i])) s.finite = false;
    s.peak = fmaxf(s.peak, fmaxf(fabsf(L[i]), fabsf(R[i])));
    sl += L[i]; sr += R[i];
    if (i < 5 || skip[i] || skip[i - 5]) continue;
    float j = fmaxf(fabsf(L[i] - L[i - 1]), fabsf(R[i] - R[i - 1]));
    float d2 = fabsf(L[i] - 2 * L[i - 1] + L[i - 2]) + fabsf(R[i] - 2 * R[i - 1] + R[i - 2]);
    // fifth difference: a raw step h gives up to 10 h, a band-limited (quintic B-spline) step far
    // less, so a hard jump stands out from the waveform's own edges.
    const std::vector<float>* ch[2] = { &L, &R };
    float h5 = 0.0f;
    for (int c = 0; c < 2; ++c) {
      const std::vector<float>& y = *ch[c];
      float d = y[i] - 5 * y[i - 1] + 10 * y[i - 2] - 10 * y[i - 3] + 5 * y[i - 4] - y[i - 5];
      h5 = fmaxf(h5, fabsf(d));
    }
    // a parameter change at block start i0 shows in d1 at i0, in d2 at i0 and i0 + 1, in the
    // fifth difference at i0 .. i0 + 5
    size_t ph = i % kMaxBlockSize;
    if (ph <= 5) s.jb = fmaxf(s.jb, h5); else s.jn = fmaxf(s.jn, h5);
    if (ph <= 1) { mb += d2; ++nb; vb.push_back(j); }
    else if (ph > 5) { mn += d2; ++nn; vn.push_back(j); }
  }
  s.dc = (float)fmax(fabs(sl / frames), fabs(sr / frames));
  s.mb = (float)(mb / nb); s.mn = (float)(mn / nn);
  // 99th percentiles: a zipper lifts all boundary samples, a rare coincidence of edges only one.
  size_t qb = vb.size() * 99 / 100, qn = vn.size() * 99 / 100;
  std::nth_element(vb.begin(), vb.begin() + qb, vb.end()); s.pb = vb[qb];
  std::nth_element(vn.begin(), vn.begin() + qn, vn.end()); s.pn = vn[qn];
  if (keep_l) { *keep_l = L; *keep_r = R; }
  if (wl) { wl->insert(wl->end(), L.begin(), L.end()); wr->insert(wr->end(), R.begin(), R.end()); }
  return s;
}

// A click: the largest boundary fifth difference 1.6 x the largest elsewhere (one hard jump), or the 99th
// percentile of the boundary jumps 1.15 x the others' (zipper), or the mean second difference
// at the boundaries 1.3 x the others' (small steps on smooth parts).
static bool Clicks(const Stats& s, float* jr, float* pr, float* mr) {
  *jr = s.jb / (s.jn + 1e-6f);
  *pr = s.pb / (s.pn + 1e-6f);
  *mr = s.mb / (s.mn + 1e-6f);
  return s.jb > 1.6f * s.jn + 0.01f || s.pb > 1.15f * s.pn + 0.002f || s.mb > 1.3f * s.mn + 1e-4f;
}

// Sweeps each extra 0 -> 1 and 1 -> 0 over 4 s at three notes and two timbre/color settings.
// DC: at most the static renders' DC + 0.01, and below 0.1 (hard sync has some DC by nature, up
// to ~0.06 on one side with MOOG STEREO at 1; the engine's DC blockers remove it).
// Twin render (hard jumps): the same sweep one block later. With a smooth control the two differ
// by about one block's worth of parameter change; a jump or a hard switch shows up as a whole
// block of difference of its own size. Measured as the RMS of the difference over 32 samples
// (limit 0.05; a hard switch of 0.6 reads ~0.4). Not for controls that move the pitch (the phases drift apart) or
// that decide per note (ACCENT CHANCE): `pitch` marks them, they rely on the boundary measures.
static void SweepVoice(Voice* v, const char* name, const float* defaults, const bool* pitch,
                       int aux_k, int aux_of, float aux_value) {
  const float notes[3] = { 36.0f, 60.0f, 84.0f };
  const float tc[2][2] = { { 0.3f, 0.25f }, { 0.8f, 0.75f } };
  std::vector<float> wl, wr;
  for (int k = 0; k < kNumVoiceExtras; ++k) {
    float base[kNumVoiceExtras];
    for (int i = 0; i < kNumVoiceExtras; ++i) base[i] = defaults[i];
    if (k == aux_k) base[aux_of] = aux_value;   // e.g. MOOG PWM RATE needs some PWM DEPTH
    bool ok_f = true, ok_dc = true, ok_click = true;
    float peak = 0, dc = 0, jr_max = 0, pr_max = 0, mr_max = 0, twin_max = 0;
    for (int ni = 0; ni < 3; ++ni) for (int s = 0; s < 2; ++s) {
      float dc_ref = 0.0f;
      for (int q = 0; q <= 10; ++q) {
        Stats st = Render(v, base, k, q * 0.1f, q * 0.1f, notes[ni], tc[s][0], tc[s][1], 24000, NULL, NULL);
        dc_ref = fmaxf(dc_ref, st.dc);
        if (!st.finite) ok_f = false;
        peak = fmaxf(peak, st.peak);
      }
      bool keep = ni == 1 && s == 0;
      for (int d = 0; d < 2; ++d) {
        float from = d ? 1.0f : 0.0f, to = d ? 0.0f : 1.0f;
        std::vector<float> L0, R0, L1, R1;
        Stats sw = Render(v, base, k, from, to, notes[ni], tc[s][0], tc[s][1], 192000,
                          keep && !d ? &wl : NULL, keep && !d ? &wr : NULL, 0, &L0, &R0);
        if (!sw.finite) ok_f = false;
        peak = fmaxf(peak, sw.peak);
        dc = fmaxf(dc, sw.dc);
        if (sw.dc > dc_ref + 0.01f || sw.dc > 0.1f) ok_dc = false;
        float jr, pr, mr;
        bool bad = Clicks(sw, &jr, &pr, &mr);
        float twin = 0.0f;
        if (!pitch[k]) {
          Render(v, base, k, from, to, notes[ni], tc[s][0], tc[s][1], 192000, NULL, NULL, 1, &L1, &R1);
          // RMS of the difference over 32 samples: an edge that moved by a fraction of a sample
          // (pulse width, phase) leaves a 3-sample spike, a jump a whole block of difference.
          double e = 0.0;
          const size_t W = 32;
          for (size_t i = 0; i < L0.size(); ++i) {
            double dl = L0[i] - L1[i], dr = R0[i] - R1[i];
            e += dl * dl + dr * dr;
            if (i >= W) {
              double ol = L0[i - W] - L1[i - W], orr = R0[i - W] - R1[i - W];
              e -= ol * ol + orr * orr;
            }
            if (i >= W) twin = fmaxf(twin, (float)sqrt(fmax(e, 0.0) / (2.0 * W)));
          }
          if (twin > 0.05f) bad = true;
        }
        if (bad) {
          ok_click = false;
          printf("  click: %s x%d %s note %.0f t %.2f c %.2f: d5 %.3f / %.3f, p99 %.4f / %.4f, d2 %.5f / %.5f (boundary / elsewhere), twin %.4f\n",
                 name, k, d ? "down" : "up", notes[ni], tc[s][0], tc[s][1], sw.jb, sw.jn, sw.pb, sw.pn, sw.mb, sw.mn, twin);
        }
        jr_max = fmaxf(jr_max, jr); pr_max = fmaxf(pr_max, pr); mr_max = fmaxf(mr_max, mr);
        twin_max = fmaxf(twin_max, twin);
      }
    }
    char msg[260];
    char tw[32];
    if (pitch[k]) snprintf(tw, sizeof(tw), "n/a (pitch)"); else snprintf(tw, sizeof(tw), "%.4f (<= 0.05)", twin_max);
    snprintf(msg, sizeof(msg), "%s x%d sweep: finite %d, peak %.2f (< 1.6), dc %.4f, boundary/elsewhere: d5 %.2f (<= 1.6), p99 %.2f (<= 1.15), d2 %.2f (<= 1.3); twin %s",
             name, k, ok_f, peak, dc, jr_max, pr_max, mr_max, tw);
    Check(ok_f && peak < 1.6f && ok_dc && ok_click, msg);
  }
  char path[128];
  snprintf(path, sizeof(path), "build/test/va_%s_sweeps.wav", name);
  WriteWav(path, wl, wr);
}

#ifdef VA_OLD
// The defaults must reproduce the previous voice. Cases: (0) static timbre / color grid, (1)
// timbre and color moving with retriggers and accents. MOOG hard sync (color >= 0.5) is checked
// apart: the previous voice missed the slave's edges that fell into a reset sample (its wrap or
// its pulse edge just before the reset) and pulse edges that moved faster than the slave while
// the width changed; each was an unfiltered step (aliasing, -22..-33 dB of inharmonic energy
// against -45..-60 dB now). That is fixed, so in sync the new voice differs at those samples and
// only has to be no rougher: its largest sample-to-sample jump must not exceed the previous one's.
static void RenderPair(Voice* nv, Voice* ov, const float* defaults, int mode, float note,
                       float t_set, float c_set, double* worst, float* jn, float* jo) {
  nv->Init(); ov->Init();
  float a[kMaxBlockSize * 2], b[kMaxBlockSize * 2];
  float pa = 0, pb = 0;
  for (size_t pos = 0; pos < 96000; pos += kMaxBlockSize) {
    VoiceParameters p;
    float ph = (float)pos / 96000.0f;
    p.note = note + (mode >= 1 ? 3.0f * ph : 0.0f);
    p.timbre = mode == 0 ? t_set : ph;
    p.color = mode == 0 ? c_set : (mode == 1 ? c_set * (1.0f - ph) : 0.55f + 0.45f * ph);
    p.trigger = (pos % 9600) < kMaxBlockSize;
    p.accent = ((pos / 9600) % 3 == 0) ? 1.0f : 0.5f;
    p.gate = (pos % 9600) < 4800;
    p.x = defaults;
    nv->Render(p, a, a + kMaxBlockSize, kMaxBlockSize);
    ov->Render(p, b, b + kMaxBlockSize, kMaxBlockSize);
    for (size_t i = 0; i < kMaxBlockSize; ++i) {
      *worst = fmax(*worst, fmax(fabs((double)a[i] - b[i]), fabs((double)a[i + kMaxBlockSize] - b[i + kMaxBlockSize])));
      if (pos + i > 0) { *jn = fmaxf(*jn, fabsf(a[i] - pa)); *jo = fmaxf(*jo, fabsf(b[i] - pb)); }
      pa = a[i]; pb = b[i];
    }
  }
}

static void Identical(Voice* nv, Voice* ov, const char* name, const float* defaults, bool moog) {
  const float notes[4] = { 30.0f, 48.0f, 67.5f, 96.0f };
  const float lv[4] = { 0.0f, 0.3f, 0.7f, 1.0f };
  double worst = 0.0;
  float jn = 0, jo = 0;
  for (int ni = 0; ni < 4; ++ni) {
    for (int ti = 0; ti < 4; ++ti) for (int ci = 0; ci < 4; ++ci) {
      if (moog && lv[ci] >= 0.5f) continue;   // sync: below
      RenderPair(nv, ov, defaults, 0, notes[ni], lv[ti], lv[ci], &worst, &jn, &jo);
    }
    RenderPair(nv, ov, defaults, 1, notes[ni], 0.0f, moog ? 0.45f : 1.0f, &worst, &jn, &jo);
  }
  char msg[200];
  snprintf(msg, sizeof(msg), "%s defaults identical to the previous voice%s (max diff %.3g)", name, moog ? ", free running" : "", worst);
  Check(worst < 1e-5, msg);
  if (moog) {
    double w2 = 0.0;
    float jn2 = 0, jo2 = 0;
    for (int ni = 0; ni < 4; ++ni) {
      RenderPair(nv, ov, defaults, 2, notes[ni], 0.0f, 0.0f, &w2, &jn2, &jo2);
      for (int ti = 0; ti < 4; ++ti) for (int ci = 2; ci < 4; ++ci)
        RenderPair(nv, ov, defaults, 0, notes[ni], lv[ti], lv[ci], &w2, &jn2, &jo2);
    }
    snprintf(msg, sizeof(msg), "%s hard sync: max jump %.3f (previous voice %.3f, the missed edges), max diff %.3g",
             name, jn2, jo2, w2);
    Check(jn2 <= jo2 + 0.01f, msg);
  }
}
#endif

int main() {
  MoogVoice moog; AcidVoice acid; UnisonVoice uni;
  TestVoice(&moog, "moog", kMoogDefaults, false);
  TestVoice(&acid, "acid", kAcidDefaults, false);
  TestVoice(&uni, "unison", kUnisonDefaults, true);
#ifdef VA_OLD
  OldMoogVoice omoog; OldAcidVoice oacid; OldUnisonVoice ouni;
  Identical(&moog, &omoog, "moog", kMoogDefaults, true);
  Identical(&acid, &oacid, "acid", kAcidDefaults, false);
  Identical(&uni, &ouni, "unison", kUnisonDefaults, false);
#endif
  // pitch / phase / per-note controls (no twin test): MOOG COARSE, PWM RATE (the LFO phase),
  // DRIFT; ACID CHANCE, DRIFT; UNISON CURVE, DRIFT.
  const bool moog_pitch[kNumVoiceExtras] = { true, false, false, true, false, true, false };
  const bool acid_pitch[kNumVoiceExtras] = { false, true, false, false, true, false, false };
  const bool uni_pitch[kNumVoiceExtras] = { false, true, false, true, false, false, false };
  SweepVoice(&moog, "moog", kMoogDefaults, moog_pitch, 3, 2, 0.7f);   // PWM RATE with depth 0.7
  SweepVoice(&acid, "acid", kAcidDefaults, acid_pitch, -1, 0, 0.0f);
  SweepVoice(&uni, "unison", kUnisonDefaults, uni_pitch, -1, 0, 0.0f);
  printf(g_fail ? "RESULT: FAIL\n" : "RESULT: PASS\n");
  return g_fail ? 1 : 0;
}
