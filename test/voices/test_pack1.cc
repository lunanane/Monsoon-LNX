// Host test for the pack-1 voices (TRIO, PHASE, LOFI, SUPERSAW).
// Build: g++ -O2 -std=c++14 -I. test/voices/test_pack1.cc stmlib/dsp/units.cc -o build/test/test_pack1.exe
//
// 1. Grid: notes 36/48/60/72 x (timbre, color) in {0, 0.5, 1}^2 with x = the voice's defaults, 1 s each
//    -> build/test/pack1_<voice>.wav (stereo, 9 combos x 4 notes in order: note outer, timbre, color).
//    Checks: finite, peak 0.3..1.5, fundamental by autocorrelation (1%) where the waveform is exactly
//    periodic at the note period.
// 2. Extras sweep: every x[k] moves slowly 0 -> 1 -> 0 (4 s) at notes 36/60/84 and three (timbre, color)
//    settings, the other extras at their defaults, a trigger every 0.5 s. Checks: finite, peak < 1.6,
//    |DC| < 0.05, and no clicks: the largest second difference during the sweep stays below
//    1.5 x (+ 0.05) the largest one of static renders at x[k] = 0, 0.25, 0.5, 0.75, 1 (stepped
//    controls may click once a step, so for them the check is reported but does not fail).
//    -> build/test/pack1_<voice>_sweep.wav (x0..x6 at note 60, timbre/color 0.5).
// 3. Defaults identical: with x = defaults the output equals the voice as it was before the extras
//    (commit 8b65246) to < 1e-5 a sample. Full comparison when the old headers are on the include path
//    as pack1_ref/old_<voice>.h (classes renamed Old<Name>Voice), e.g.
//      mkdir -p <dir>/pack1_ref && for v in trio phase supersaw lofi; do git show 8b65246:monsoon/dsp/voices/$v.h |
//        sed -e 's/\([A-Z][a-z]*\)Voice\b/Old\1Voice/g' -e 's/MONSOON_DSP_VOICES_/OLD_/g' > <dir>/pack1_ref/old_$v.h; done
//      g++ ... -I<dir> ...
//    Always: fingerprints (sums over a render) recorded from that commit.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <vector>
#include "monsoon/dsp/voices/trio.h"
#include "monsoon/dsp/voices/phase.h"
#include "monsoon/dsp/voices/lofi.h"
#include "monsoon/dsp/voices/supersaw.h"
#include "test/wav.h"

#if defined(__has_include)
#if __has_include("pack1_ref/old_trio.h") && __has_include("pack1_ref/old_phase.h") && \
    __has_include("pack1_ref/old_lofi.h") && __has_include("pack1_ref/old_supersaw.h")
#define HAVE_PACK1_REF 1
#include "pack1_ref/old_trio.h"
#include "pack1_ref/old_phase.h"
#include "pack1_ref/old_lofi.h"
#include "pack1_ref/old_supersaw.h"
#endif
#endif

using namespace monsoon;

static int g_fail = 0, g_pass = 0;
static void Report(bool ok, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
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
static void RunVoice(const char* name, const float* defaults, bool (*exact)(float, float)) {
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
          p.gate = true; p.x = defaults;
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

// ---- extras sweep ----------------------------------------------------------------------------------
struct Stats {
  bool finite;
  float peak, dc, d2;
};

// Renders `secs` seconds; x[k] follows xk(t) (t = 0..1 over the render), the others the defaults.
template <class V>
static Stats Render(V* v, const float* defaults, int k, float (*xk)(float, float), float xarg, float note,
                    float timbre, float color, float secs, std::vector<float>* ol, std::vector<float>* orr) {
  v->Init();
  int blocks = int(secs * 48000.0f) / 32;
  float x[kNumVoiceExtras];
  for (int i = 0; i < kNumVoiceExtras; ++i) x[i] = defaults[i];
  Stats s = {true, 0.0f, 0.0f, 0.0f};
  double sum[2] = {0, 0};
  float h1[2] = {0, 0}, h2[2] = {0, 0};
  for (int b = 0; b < blocks; ++b) {
    x[k] = xk(float(b) / float(blocks), xarg);
    VoiceParameters p;
    p.note = note; p.timbre = timbre; p.color = color; p.accent = 0.5f;
    p.trigger = (b % 750) == 0;  // every 0.5 s
    p.gate = (b % 750) < 600;
    p.x = x;
    float l[32], r[32];
    v->Render(p, l, r, 32);
    for (int n = 0; n < 32; ++n) {
      float y[2] = {l[n], r[n]};
      for (int c = 0; c < 2; ++c) {
        if (!isfinite(y[c])) { s.finite = false; y[c] = 0.0f; }
        s.peak = fmaxf(s.peak, fabsf(y[c]));
        sum[c] += y[c];
        // not in the two blocks from a trigger: the voice's own note-on changes (PHASE's DCW env,
        // SUPERSAW's reset) are the engine envelope's business
        if ((b % 750) >= 2) s.d2 = fmaxf(s.d2, fabsf(y[c] - 2.0f * h1[c] + h2[c]));
        h2[c] = h1[c];
        h1[c] = y[c];
      }
      if (ol) { ol->push_back(l[n]); orr->push_back(r[n]); }
    }
  }
  double n = double(blocks) * 32.0;
  s.dc = float(fmax(fabs(sum[0] / n), fabs(sum[1] / n)));
  return s;
}

static float XConst(float, float a) { return a; }
static float XSweep(float t, float) { return t < 0.5f ? 2.0f * t : 2.0f - 2.0f * t; }

template <class V>
static void SweepExtras(const char* name, const float* defaults, const bool* stepped) {
  V* v = new V();
  const float notes[3] = {36.0f, 60.0f, 84.0f};
  const float tc[3][2] = {{0.5f, 0.5f}, {0.0f, 0.0f}, {1.0f, 0.8f}};
  std::vector<float> L, R;
  for (int k = 0; k < kNumVoiceExtras; ++k) {
    bool ok_fin = true, ok_peak = true, ok_dc = true, ok_click = true;
    float worst_peak = 0, worst_dc = 0, worst_ratio = 0;
    for (int ni = 0; ni < 3; ++ni)
      for (int ti = 0; ti < 3; ++ti) {
        float note = notes[ni], t = tc[ti][0], c = tc[ti][1];
        bool keep = ni == 1 && ti == 0;
        Stats s = Render(v, defaults, k, XSweep, 0.0f, note, t, c, 4.0f, keep ? &L : 0, keep ? &R : 0);
        float ref = 0.0f, ref_dc = 0.0f;
        for (int j = 0; j <= 4; ++j) {
          Stats r = Render(v, defaults, k, XConst, 0.25f * float(j), note, t, c, 1.0f, 0, 0);
          ref = fmaxf(ref, r.d2);
          ref_dc = fmaxf(ref_dc, r.dc);
          if (!r.finite) ok_fin = false;
          if (r.peak >= 1.6f) ok_peak = false;
          worst_peak = fmaxf(worst_peak, r.peak);
        }
        if (!s.finite) ok_fin = false;
        if (s.peak >= 1.6f) ok_peak = false;
        if (s.dc >= 0.05f + ref_dc) ok_dc = false;  // the voices' own DC (see below) is not the sweep's
        if (s.dc >= 0.05f) printf("  %s x%d note %.0f t %.1f c %.1f: |DC| %.3f (static max %.3f)\n", name, k, note, t, c, s.dc, ref_dc);
        float ratio = s.d2 / (1.5f * ref + 0.05f);
        if (ratio >= 1.0f) {
          if (!stepped[k]) ok_click = false;
          printf("  %s x%d note %.0f t %.1f c %.1f: sweep d2 %.3f vs static %.3f%s\n", name, k, note, t, c,
                 s.d2, ref, stepped[k] ? " (stepped, allowed)" : "");
        }
        worst_peak = fmaxf(worst_peak, s.peak);
        worst_dc = fmaxf(worst_dc, s.dc);
        worst_ratio = fmaxf(worst_ratio, ratio);
      }
    Report(ok_fin && ok_peak && ok_dc && ok_click,
           "%s x%d sweep: finite %d, peak %.2f, |DC| %.4f, click ratio %.2f%s", name, k, ok_fin, worst_peak,
           worst_dc, worst_ratio, stepped[k] ? " (stepped)" : "");
  }
  char path[128];
  snprintf(path, sizeof path, "build/test/pack1_%s_sweep.wav", name);
  WriteWav(path, L, R);
  delete v;
}

// ---- defaults identical ----------------------------------------------------------------------------
// A scenario: note, timbre, color, accent; timbre and color move in the last one; triggers every 0.25 s.
struct Scenario {
  float note, timbre, color, accent;
  bool moving;
};
static const Scenario kScen[] = {
    {36, 0.0f, 0.0f, 0.5f, false}, {48, 0.33f, 0.2f, 0.2f, false}, {60, 0.5f, 0.5f, 0.5f, false},
    {72, 0.7f, 0.8f, 0.9f, false}, {84, 1.0f, 1.0f, 0.5f, false},  {100, 0.9f, 0.4f, 0.5f, false},
    {55, 0.0f, 0.0f, 0.5f, true},  {67, 0.0f, 0.0f, 0.7f, true}};
const int kNumScen = 8;

template <class V>
static void RenderScenario(V* v, const Scenario& sc, const float* defaults, std::vector<float>* out) {
  v->Init();
  out->clear();
  for (int b = 0; b < 1500; ++b) {
    VoiceParameters p;
    float t = float(b) / 1500.0f;
    p.note = sc.note + (sc.moving ? 2.0f * sinf(6.2831853f * 1.3f * t) : 0.0f);
    p.timbre = sc.moving ? t : sc.timbre;
    p.color = sc.moving ? 1.0f - t : sc.color;
    p.accent = sc.accent;
    p.trigger = (b % 375) == 0;
    p.gate = (b % 375) < 300;
    p.x = defaults;
    float l[32], r[32];
    v->Render(p, l, r, 32);
    for (int n = 0; n < 32; ++n) { out->push_back(l[n]); out->push_back(r[n]); }
  }
}

// Fingerprint of a scenario: sum, sum of squares, sum of |x|, sum of x[i] x[i+1] (double).
static void Fingerprint(const std::vector<float>& x, double fp[4]) {
  fp[0] = fp[1] = fp[2] = fp[3] = 0;
  for (size_t i = 0; i < x.size(); ++i) {
    fp[0] += x[i]; fp[1] += double(x[i]) * x[i]; fp[2] += fabs(x[i]);
    if (i + 2 < x.size()) fp[3] += double(x[i]) * x[i + 2];
  }
}

// Recorded from the voices of commit 8b65246 (regenerate: test_pack1 --fingerprints with pack1_ref).
static const double kTrioFingerprints[kNumScen][4] = {
  {66.389225618680939, 25732.15181221571, 43704.786145137856, 25729.913903405988},
  {1618.4476525670325, 9838.8210722833683, 24780.681318475486, 9709.5110071063918},
  {740.74500872101635, 33335.619699006718, 50040.270778276026, 33003.28872304831},
  {-4020.4662869423628, 29333.108509637255, 44589.538208052516, 28200.188638576394},
  {-99.139183238148689, 3746.0610666743692, 14695.515874236822, 2685.5574006180809},
  {-6.9750021807849407, 8908.5599997226036, 24004.397448729724, 6679.9661933787984},
  {-102.56076520381612, 13952.371865117859, 29968.880040609132, 13751.32134395299},
  {934.70298316994013, 15708.026530411893, 30980.668318866876, 15304.725003605272},
};
static const double kPhaseFingerprints[kNumScen][4] = {
  {70.694876873632893, 26366.23107538679, 45283.736480193911, 26363.937909003267},
  {-49.992837603203952, 38519.172380711825, 56996.501995182596, 38510.304916376437},
  {564.49430742394179, 27125.224387785885, 43917.15124406945, 27057.083611263311},
  {-581.76892807101831, 13558.779488576238, 29921.12933537364, 9892.1386345148167},
  {-284.10374969430268, 23643.846695042772, 41664.371057892218, -4946.0637114488181},
  {-50.976962938904762, 26513.881787832135, 45358.601705595851, 20447.726329645098},
  {-14.596646093763411, 26242.587084450988, 43330.786613001954, 26104.350343302423},
  {-18.835354875191115, 26250.554642653951, 43353.338759834296, 25736.965672344711},
};
static const double kLofiFingerprints[kNumScen][4] = {
  {130.73593866825104, 13784.497268058873, 24072.521120786667, 13664.872202517654},
  {166.552978515625, 31816.910235911608, 47793.811767578125, 31492.967302858829},
  {127.5625, 48186.455078125, 61259.8125, 48000.878273010254},
  {-131.75, 28788.96875, 45224, 27730.755859375},
  {62784, 96000, 96000, 92166},
  {-660, 96000, 96000, 63514},
  {5033.566650390625, 49106.651904553175, 59827.108154296875, 46618.609463572502},
  {1345.894287109375, 49075.294321149588, 59803.277099609375, 43851.747898131609},
};
static const double kSupersawFingerprints[kNumScen][4] = {
  {66.297904427701496, 4084.3401909204995, 14746.209272666267, 4048.3872476981569},
  {-19.717824216711961, 4730.7961945304251, 16431.841676788044, 4658.9825580065581},
  {-2.7595622728024409, 4406.5976994619559, 16505.465438539723, 4267.3331888196244},
  {5.8445188583655181, 3859.7481223818813, 15452.852204751531, 3598.2447113582348},
  {7.9666166804854583, 3309.1633124976502, 14220.539425534422, 2854.6865871007003},
  {1.3023847946196838, 3095.3190184894506, 13911.281162558615, 2198.9964012797845},
  {11.147399172003652, 4506.5000225728827, 16394.901951977241, 4399.188143512386},
  {0.33128251724065194, 4141.9476341332966, 15807.232332484275, 3935.6982812895235},
};

template <class V, class O>
static void CompareDefaults(const char* name, const float* defaults, const double (*fps)[4]) {
  V* v = new V();
  std::vector<float> a;
  bool fp_ok = true;
  double fp_err = 0;
  for (int s = 0; s < kNumScen; ++s) {
    RenderScenario(v, kScen[s], defaults, &a);
    double fp[4];
    Fingerprint(a, fp);
    // 1e-5 a sample over 96000 samples: allow 1e-5 x the scale of each sum, plus a little
    double n = double(a.size());
    double tol[4] = {1e-5 * n, 2e-5 * n, 1e-5 * n, 2e-5 * n};
    for (int j = 0; j < 4; ++j) {
      double e = fabs(fp[j] - fps[s][j]);
      fp_err = fmax(fp_err, e / tol[j]);
      if (e > tol[j]) fp_ok = false;
    }
  }
  Report(fp_ok, "%s defaults: fingerprints match the pre-extras voice (worst %.3f of tolerance)", name, fp_err);
#ifdef HAVE_PACK1_REF
  O* o = new O();
  std::vector<float> b;
  float worst = 0;
  for (int s = 0; s < kNumScen; ++s) {
    RenderScenario(v, kScen[s], defaults, &a);
    RenderScenario(o, kScen[s], defaults, &b);
    for (size_t i = 0; i < a.size(); ++i) worst = fmaxf(worst, fabsf(a[i] - b[i]));
  }
  Report(worst < 1e-5f, "%s defaults: identical to the pre-extras voice, max diff %.3g", name, worst);
  delete o;
#else
  printf("SKIP %s defaults: sample comparison (pack1_ref/old_*.h not on the include path)\n", name);
#endif
  delete v;
}

#ifndef HAVE_PACK1_REF
struct OldTrioVoice {};
struct OldPhaseVoice {};
struct OldLofiVoice {};
struct OldSupersawVoice {};
#endif

int main(int argc, char** argv) {
#ifdef HAVE_PACK1_REF
  if (argc > 1 && !strcmp(argv[1], "--fingerprints")) {  // regenerate the .inc from the old voices
    const char* names[4] = {"Trio", "Phase", "Lofi", "Supersaw"};
    for (int vi = 0; vi < 4; ++vi) {
      printf("static const double k%sFingerprints[%d][4] = {\n", names[vi], kNumScen);
      for (int s = 0; s < kNumScen; ++s) {
        std::vector<float> a;
        if (vi == 0) { OldTrioVoice o; RenderScenario(&o, kScen[s], kTrioDefaults, &a); }
        if (vi == 1) { OldPhaseVoice o; RenderScenario(&o, kScen[s], kPhaseDefaults, &a); }
        if (vi == 2) { OldLofiVoice o; RenderScenario(&o, kScen[s], kLofiDefaults, &a); }
        if (vi == 3) { OldSupersawVoice o; RenderScenario(&o, kScen[s], kSupersawDefaults, &a); }
        double fp[4];
        Fingerprint(a, fp);
        printf("  {%.17g, %.17g, %.17g, %.17g},\n", fp[0], fp[1], fp[2], fp[3]);
      }
      printf("};\n");
    }
    return 0;
  }
#else
  (void)argc; (void)argv;
#endif
  RunVoice<TrioVoice>("trio", kTrioDefaults, [](float, float c) { return c == 0.0f; });
  RunVoice<PhaseVoice>("phase", kPhaseDefaults, [](float, float) { return true; });
  RunVoice<LofiVoice>("lofi", kLofiDefaults, [](float t, float c) { return c == 0.0f && t < 0.9f; });
  RunVoice<SupersawVoice>("supersaw", kSupersawDefaults, [](float t, float) { return t == 0.0f; });

  static const bool kTrioStepped[7] = {true, false, false, false, false, false, true};
  static const bool kPhaseStepped[7] = {false, false, false, false, false, false, false};
  static const bool kLofiStepped[7] = {false, false, false, true, true, false, true};
  static const bool kSupersawStepped[7] = {false, false, false, false, false, false, false};
  SweepExtras<TrioVoice>("trio", kTrioDefaults, kTrioStepped);
  SweepExtras<PhaseVoice>("phase", kPhaseDefaults, kPhaseStepped);
  SweepExtras<LofiVoice>("lofi", kLofiDefaults, kLofiStepped);
  SweepExtras<SupersawVoice>("supersaw", kSupersawDefaults, kSupersawStepped);

  CompareDefaults<TrioVoice, OldTrioVoice>("trio", kTrioDefaults, kTrioFingerprints);
  CompareDefaults<PhaseVoice, OldPhaseVoice>("phase", kPhaseDefaults, kPhaseFingerprints);
  CompareDefaults<LofiVoice, OldLofiVoice>("lofi", kLofiDefaults, kLofiFingerprints);
  CompareDefaults<SupersawVoice, OldSupersawVoice>("supersaw", kSupersawDefaults, kSupersawFingerprints);

  printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
