// Host test for the Plaits voices (bank indices 10..31).
// Build (from the repo root; the Plaits sources are needed by bank.cc for every test that links it):
//   g++ -O2 -std=gnu++14 -DTEST -I. test/voices/test_plaits.cc monsoon/dsp/voices/bank.cc
//       monsoon/dsp/voices/plaits_voice.cc plaits/plaits_resources.cc plaits/dsp/*/*.cc
//       stmlib/dsp/units.cc stmlib/utils/random.cc -o build/test/test_plaits.exe
// For every Plaits voice: the RAM the engine needs (against kPlaitsRegionSize),
// the time SelectVoice takes, triggered notes at 3 pitches with the stock x,
// then a sweep of each control (TIMBRE, COLOR, x0..x6) with a note every 0.25 s.
// Checks: no NaN/Inf, peak < 2, DC, not silent. Prints the RMS (against the
// Monsoon voices' RMS, for the loudness match) and the host time per 12-frame
// block (against the Monsoon voices, whose M4 cycle counts are in their headers).
// Writes build/test/plaits/<index>_<name>.wav.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <chrono>
#include <vector>
#include "monsoon/dsp/voices/bank.h"
#include "monsoon/dsp/voices/plaits_voice.h"
#include "test/wav.h"

using namespace monsoon;
typedef std::chrono::high_resolution_clock Clock;

static int fails = 0;

struct Stats {
  double peak, sum_l, sum_r, sq;
  long n;
  bool finite;
  void Reset() { peak = sum_l = sum_r = sq = 0; n = 0; finite = true; }
  void Add(float l, float r) {
    if (!std::isfinite(l) || !std::isfinite(r)) { finite = false; return; }
    peak = std::max(peak, (double)std::max(fabsf(l), fabsf(r)));
    sum_l += l; sum_r += r; sq += 0.5 * (l * l + r * r); ++n;
  }
  double rms() const { return n ? sqrt(sq / n) : 0; }
  double dc() const { return n ? std::max(fabs(sum_l), fabs(sum_r)) / n : 0; }
};

// Renders `blocks` 12-frame blocks; trigger every `retrig` blocks (0 = only the
// first), the gate held for `gate` blocks after each trigger.
static double Play(Voice* v, VoiceParameters& p, int blocks, int retrig, int gate,
                   std::vector<float>& wl, std::vector<float>& wr, Stats& st,
                   int sweep = -1, float* xs = NULL) {
  float l[12], r[12];
  double t = 0;
  int since = 0;
  for (int b = 0; b < blocks; ++b) {
    if (sweep >= 0) {
      float s = (float)b / (blocks - 1);
      if (sweep == 0) p.timbre = s;
      else if (sweep == 1) p.color = s;
      else xs[sweep - 2] = s;
    }
    p.trigger = b == 0 || (retrig && b % retrig == 0);
    if (p.trigger) since = 0;
    p.gate = since < gate;
    ++since;
    auto t0 = Clock::now();
    v->Render(p, l, r, 12);
    t += std::chrono::duration<double>(Clock::now() - t0).count();
    for (int i = 0; i < 12; ++i) { st.Add(l[i], r[i]); wl.push_back(l[i]); wr.push_back(r[i]); }
  }
  return t;
}

int main() {
  system("mkdir build\\test\\plaits 2> nul");
  system("mkdir -p build/test/plaits 2> /dev/null");
  const int kBlocksPerSecond = 4000;

  // 1. RAM: every engine's object + allocations, against the region.
  static uint8_t big[65536];
  size_t worst = 0;
  for (int m = 0; m < kNumPlaitsModels; ++m) {
    size_t used = PlaitsVoice::MeasureEngine(m, big, sizeof(big));
    worst = std::max(worst, used);
    bool ok = used + 8 <= kPlaitsRegionSize;
    if (!ok) ++fails;
    printf("%s ram %-9s %6u bytes (host sizes)\n", ok ? "PASS" : "FAIL", kPlaitsNames[m], (unsigned)used);
  }
  printf("     region %u bytes, largest need %u\n", (unsigned)kPlaitsRegionSize, (unsigned)worst);

  // 2. Monsoon voices: RMS and time, the reference.
  double ref_rms = 0, ref_time = 0;
  for (int v = 0; v < kFirstPlaitsVoice; ++v) {
    float xs[kNumVoiceExtras];
    const float* d = GetVoiceDefaults(v);
    for (int k = 0; k < kNumVoiceExtras; ++k) xs[k] = d[k];
    Voice* voice = SelectVoice(v);
    VoiceParameters p = { 48.0f, 0.5f, 0.5f, 0.5f, true, true, xs };
    std::vector<float> wl, wr; Stats st; st.Reset();
    double t = Play(voice, p, kBlocksPerSecond, 0, 1 << 30, wl, wr, st);
    ref_rms += st.rms() / kFirstPlaitsVoice;
    ref_time += t / kBlocksPerSecond / kFirstPlaitsVoice;
    printf("     ref %-9s rms %.3f peak %.3f  %.2f us/block\n", GetVoiceName(v), st.rms(), st.peak,
           1e6 * t / kBlocksPerSecond);
  }
  printf("     Monsoon voices: mean rms %.3f, mean %.2f us/block\n\n", ref_rms, 1e6 * ref_time);

  // 3. The Plaits voices.
  for (int v = kFirstPlaitsVoice; v < kNumVoices; ++v) {
    float xs[kNumVoiceExtras];
    const float* d = GetVoiceDefaults(v);
    auto t0 = Clock::now();
    Voice* voice = SelectVoice(v);
    double t_select = std::chrono::duration<double>(Clock::now() - t0).count();
    std::vector<float> wl, wr;
    Stats notes; notes.Reset();
    Stats all; all.Reset();
    double t_notes = 0, t_worst = 0;
    // Notes at 3 pitches, 0.5 s held + 0.25 s released each, stock settings.
    const float pitches[3] = { 36.0f, 60.0f, 84.0f };
    for (int n = 0; n < 3; ++n) {
      for (int k = 0; k < kNumVoiceExtras; ++k) xs[k] = d[k];
      VoiceParameters p = { pitches[n], 0.5f, 0.5f, 0.5f, true, true, xs };
      Stats st; st.Reset();
      double t = Play(voice, p, kBlocksPerSecond * 3 / 4, 0, kBlocksPerSecond / 2, wl, wr, st);
      t_notes += t;
      notes.finite &= st.finite;
      notes.peak = std::max(notes.peak, st.peak);
      notes.sq += st.sq; notes.n += st.n; notes.sum_l += st.sum_l; notes.sum_r += st.sum_r;
    }
    // Sweeps: TIMBRE, COLOR, x0..x6, 2 s each, a note every 0.25 s.
    for (int s = 0; s < 2 + kNumVoiceExtras; ++s) {
      for (int k = 0; k < kNumVoiceExtras; ++k) xs[k] = d[k];
      VoiceParameters p = { 48.0f, 0.5f, 0.5f, 0.5f, true, true, xs };
      Stats st; st.Reset();
      double t = Play(voice, p, kBlocksPerSecond * 2, kBlocksPerSecond / 4, kBlocksPerSecond / 8,
                      wl, wr, st, s, xs);
      t_worst = std::max(t_worst, t / (kBlocksPerSecond * 2));
      all.finite &= st.finite;
      all.peak = std::max(all.peak, st.peak);
      all.sq += st.sq; all.n += st.n; all.sum_l += st.sum_l; all.sum_r += st.sum_r;
    }
    bool finite = notes.finite && all.finite;
    double peak = std::max(notes.peak, all.peak);
    double dc = notes.dc();
    bool ok = finite && peak < 2.0 && dc < 0.05 && notes.rms() > 0.01 && all.rms() > 0.005;
    if (!ok) ++fails;
    double t_mean = t_notes / (kBlocksPerSecond * 9 / 4);
    printf("%s %2d %-9s peak %.2f (notes %.2f) rms %.3f (%+.1f dB vs Monsoon) dc %.4f | %.2f us/block (x%.1f), "
           "sweeps worst %.2f (x%.1f) | select %.0f us\n",
           ok ? "PASS" : "FAIL", v, GetVoiceName(v), peak, notes.peak, notes.rms(),
           20 * log10(notes.rms() / ref_rms + 1e-9), dc, 1e6 * t_mean, t_mean / ref_time,
           1e6 * t_worst, t_worst / ref_time, 1e6 * t_select);
    if (!finite) printf("     NaN/Inf!\n");
    char path[128];
    snprintf(path, sizeof(path), "build/test/plaits/%02d_%s.wav", v, GetVoiceName(v));
    WriteWav(path, wl, wr);
  }
  printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASS", fails);
  return fails ? 1 : 0;
}
