// The cloud on its own: musical phrases from the real voices (rendered dry by
// the engine), through the granular send in different settings. Writes
// build/cloud/<name>.wav (dry + wet, limited) and prints per scenario: the
// wet level, stereo correlation, clicks found in the wet signal, the average
// number of grains and the host time of the cloud per 24-frame block.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <chrono>
#include <vector>
#include <new>
#include <algorithm>
#include "monsoon/dsp/engine.h"
#include "monsoon/dsp/cloud.h"
#include "monsoon/settings.h"
#include "monsoon/dsp/voices/bank.h"
#include "test/wav.h"

using namespace monsoon;

static int16_t engine_buffer[kCloudBufferAlloc];
static uint16_t engine_reverb[kReverbBufferSize];
static int16_t cloud_buffer[kCloudBufferAlloc];
static uint16_t cloud_reverb[kReverbBufferSize];

enum Pattern { PAD, PLUCK, ACID, LEAD, DRONE };

struct Scenario {
  const char* name;
  const char* title;
  int voice;
  Pattern pattern;
  float send, mood, mood_end;  // mood_end >= 0: sweep over the phrase
  float size, density, feedback, scatter;
  float freeze_at;             // seconds, < 0 = never
  float seconds;
};

static const Scenario kScenarios[] = {
  // MOOD tour on a pad (strings) and a pluck (plinky).
  { "pad_m0_dark", "Pad, MOOD 0: dark", 2, PAD, 0.45f, 0.00f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m1_melancholic", "Pad, MOOD 1: melancholic", 2, PAD, 0.45f, 1/7.f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m2_warm", "Pad, MOOD 2: warm", 2, PAD, 0.45f, 2/7.f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m3_wash", "Pad, MOOD 3: wash (the Blade Runner scatter)", 2, PAD, 0.45f, 3/7.f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m4_airy", "Pad, MOOD 4: airy", 2, PAD, 0.45f, 4/7.f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m5_euphoric", "Pad, MOOD 5: euphoric", 2, PAD, 0.45f, 5/7.f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m6_sparkling", "Pad, MOOD 6: sparkling", 2, PAD, 0.45f, 6/7.f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pad_m7_chaotic", "Pad, MOOD 7: chaotic", 2, PAD, 0.45f, 1.0f, -1, .5f, .5f, .5f, .5f, -1, 12 },
  { "pluck_m0_dark", "Pluck, MOOD 0: dark", 0, PLUCK, 0.5f, 0.00f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m1_melancholic", "Pluck, MOOD 1: melancholic", 0, PLUCK, 0.5f, 1/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m2_warm", "Pluck, MOOD 2: warm", 0, PLUCK, 0.5f, 2/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m3_wash", "Pluck, MOOD 3: wash", 0, PLUCK, 0.5f, 3/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m4_airy", "Pluck, MOOD 4: airy", 0, PLUCK, 0.5f, 4/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m5_euphoric", "Pluck, MOOD 5: euphoric", 0, PLUCK, 0.5f, 5/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m6_sparkling", "Pluck, MOOD 6: sparkling", 0, PLUCK, 0.5f, 6/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "pluck_m7_chaotic", "Pluck, MOOD 7: chaotic", 0, PLUCK, 0.5f, 1.0f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  // The one-knob journey: MOOD swept from 0 to 1 under a held pad and a lead.
  { "sweep_pad", "MOOD swept 0 → 1 under a pad (Strings)", 2, PAD, 0.45f, 0.0f, 1.0f, .5f, .5f, .5f, .5f, -1, 30 },
  { "sweep_lead", "MOOD swept 0 → 1 under a lead (Supersaw)", 2, LEAD, 0.45f, 0.0f, 1.0f, .5f, .5f, .5f, .5f, -1, 30 },
  // Voices through the wash.
  { "wash_supersaw", "Blade Runner: Supersaw lead in the wash, wide scatter", 2, LEAD, 0.5f, 3/7.f, -1, .6f, .5f, .55f, .8f, -1, 16 },
  { "wash_unison", "Unison pad in the wash, long grains", 2, PAD, 0.45f, 3/7.f, -1, .8f, .5f, .6f, .6f, -1, 14 },
  { "wash_phase_drone", "Phase drone in the wash, more density", 1, DRONE, 0.4f, 0.4f, -1, .5f, .75f, .55f, .7f, -1, 14 },
  // Other settings.
  { "shimmer_give", "Give pad, euphoric with feedback up (shimmer)", 3, PAD, 0.45f, 5/7.f, -1, .5f, .5f, .8f, .5f, -1, 14 },
  { "freeze_pluck", "Pluck, wash, frozen after 4 s (feedback to the top)", 0, PLUCK, 0.5f, 3/7.f, -1, .5f, .5f, .5f, .6f, 4.0f, 12 },
  { "scatter_min_pluck", "Pluck, airy, scatter at 0 (tight, narrow)", 0, PLUCK, 0.5f, 4/7.f, -1, .5f, .5f, .5f, 0.0f, -1, 10 },
  { "scatter_max_pluck", "Pluck, airy, scatter at max (spread everywhere)", 0, PLUCK, 0.5f, 4/7.f, -1, .5f, .5f, .5f, 1.0f, -1, 10 },
  { "acid_sparkling", "Acid line, sparkling, short grains", 1, ACID, 0.45f, 6/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
  { "acid_dark_dense", "Acid line, dark, dense small grains", 1, ACID, 0.45f, 0.05f, -1, .25f, .9f, .5f, .5f, -1, 10 },
  { "moog_melancholic", "Moog lead, melancholic", 1, LEAD, 0.45f, 1/7.f, -1, .5f, .5f, .5f, .5f, -1, 14 },
  { "trio_chaotic_freeze", "Trio plucks, chaotic, frozen after 3 s", 0, PLUCK, 0.5f, 1.0f, -1, .5f, .5f, .5f, .5f, 3.0f, 10 },
  { "freeze_toggle_pad", "Stress: wash pad, freeze toggled every 0.7 s", 2, PAD, 0.45f, 3/7.f, -1, .5f, .5f, .5f, .5f, -2.0f, 12 },
  { "freeze_toggle_shimmer", "Stress: euphoric pad, freeze toggled every 0.45 s", 2, PAD, 0.45f, 5/7.f, -1, .5f, .5f, .5f, .5f, -3.0f, 10 },
  { "lofi_warm", "Lofi plucks, warm", 0, PLUCK, 0.5f, 2/7.f, -1, .5f, .5f, .5f, .5f, -1, 10 },
};

static void SetupPatch(const Scenario& s, Patch* p) {
  InitPatch(p);
  p->voice = s.voice;
  LoadVoiceDefaults(p, s.voice);
  p->p[P_CLOUD_SEND] = 0.0f;  // the engine's own cloud stays silent
  p->p[P_SUB] = 0.15f;
  p->p[P_RESONANCE] = 0.25f;
  switch (s.pattern) {
    case PAD:
      p->p[P_ENVELOPE] = 0.75f;
      p->p[P_CUTOFF] = 0.55f; p->p[P_ENV_DEPTH] = 0.18f;
      p->p[P_VOICE_1] = 0.4f; p->p[P_VOICE_2] = 0.5f;
      break;
    case PLUCK:
      p->p[P_ENVELOPE] = 0.125f;
      p->p[P_CUTOFF] = 0.45f; p->p[P_ENV_DEPTH] = 0.45f;
      p->p[P_VOICE_1] = 0.3f; p->p[P_VOICE_2] = 0.4f;
      break;
    case ACID:
      p->p[P_ENVELOPE] = 0.06f;
      p->p[P_CUTOFF] = 0.3f; p->p[P_ENV_DEPTH] = 0.60f;
      p->p[P_RESONANCE] = 0.7f; p->p[P_SUB] = 0.0f;
      p->p[P_VOICE_1] = 0.2f;
      break;
    case LEAD:
      p->p[P_ENVELOPE] = 0.625f;
      p->p[P_CUTOFF] = 0.55f; p->p[P_ENV_DEPTH] = 0.15f;
      p->p[P_GLIDE] = 0.35f; p->p[P_VOICE_1] = 0.5f;
      break;
    case DRONE:
      p->p[P_ENVELOPE] = 0.75f;
      p->p[P_CUTOFF] = 0.5f; p->p[P_ENV_DEPTH] = 0.08f;
      p->p[P_VOICE_1] = 0.6f; p->p[P_VOICE_2] = 0.6f;
      break;
  }
}

// The note, gate and trigger at time t (seconds); notes stop 3 s before the
// end so the tail can be heard.
static void PatternAt(Pattern pattern, float t, float stop, float* note,
                      bool* gate, int* step_out) {
  static const float pad[] = { 45, 52, 48, 43 };
  static const float pluck[] = { 57, 60, 64, 69, 67, 64, 60, 62 };
  static const float acid[] = { 36, 36, 48, 36, 39, 36, 43, 46 };
  static const float lead[] = { 57, 64, 62, 60, 59, 55 };
  float len = 1.0f, gate_len = 1.0f;
  const float* seq = pad;
  int n = 4;
  switch (pattern) {
    case PAD: len = 2.4f; gate_len = 2.0f; seq = pad; n = 4; break;
    case PLUCK: len = 0.25f; gate_len = 0.05f; seq = pluck; n = 8; break;
    case ACID: len = 0.125f; gate_len = 0.06f; seq = acid; n = 8; break;
    case LEAD: len = 1.2f; gate_len = 1.0f; seq = lead; n = 6; break;
    case DRONE: len = 6.0f; gate_len = 5.5f; seq = pad; n = 4; break;
  }
  int step = static_cast<int>(t / len);
  float in_step = t - step * len;
  *note = seq[step % n];
  *gate = t < stop && in_step < gate_len;
  *step_out = t < stop ? step : -1;
}

int main(int argc, char** argv) {
  const char* only = argc > 1 ? argv[1] : NULL;
  int fails = 0;
  printf("%-22s %6s %6s %6s %5s %6s %5s %7s\n", "scenario", "wetRMS", "wetPk",
         "mixPk", "corr", "clicks", "grain", "us/blk");
  for (const Scenario& s : kScenarios) {
    if (only && !strstr(s.name, only)) continue;
    void* mem = calloc(1, sizeof(Engine));
    Engine& engine = *new (mem) Engine();
    engine.Init(engine_buffer, engine_reverb);
    void* cmem = calloc(1, sizeof(Cloud));
    Cloud& cloud = *new (cmem) Cloud();
    cloud.Init(cloud_buffer, cloud_reverb);
    Limiter limiter;
    limiter.Init();

    Patch patch;
    SetupPatch(s, &patch);
    std::vector<float> L, R;
    std::vector<float> WL, WR;
    std::vector<size_t> onsets;
    clouds::ShortFrame in[kCodecBlockSize] = {};
    clouds::ShortFrame out[kCodecBlockSize];
    const int blocks = static_cast<int>(48000 * s.seconds / kCodecBlockSize);
    const float stop = s.seconds - 3.0f;
    int last_step = -1;
    double t_cloud = 0, grains = 0, wet_e = 0, lr = 0, ll = 0, rr = 0;
    float wet_peak = 0, mix_peak = 0;
    bool nan = false;
    for (int b = 0; b < blocks; ++b) {
      float t = b * kCodecBlockSize / 48000.0f;
      EngineInput ei;
      bool gate;
      int step;
      PatternAt(s.pattern, t, stop, &ei.note, &gate, &step);
      ei.trigger = step >= 0 && step != last_step;
      last_step = step;
      if (ei.trigger) onsets.push_back(WL.size());
      ei.hold = gate && (s.pattern == PAD || s.pattern == LEAD || s.pattern == DRONE);
      ei.gate = gate;
      ei.resonance = patch.p[P_RESONANCE];
      engine.Process(patch, ei, in, out, kCodecBlockSize);

      float dl[kCodecBlockSize], dr[kCodecBlockSize];
      float wl[kCodecBlockSize], wr[kCodecBlockSize];
      for (size_t i = 0; i < kCodecBlockSize; ++i) {
        dl[i] = out[i].l / 32768.0f;
        dr[i] = out[i].r / 32768.0f;
      }
      CloudControls cc;
      cc.send = s.send;
      cc.mood = s.mood_end >= 0 ? s.mood + (s.mood_end - s.mood) * (t / stop > 1 ? 1 : t / stop) : s.mood;
      cc.size = s.size;
      cc.density = s.density;
      cc.scatter = s.scatter;
      cc.reverb_hp = 0.0f;
      cc.feedback = s.freeze_at >= 0 && t >= s.freeze_at ? 1.0f : s.feedback;
      if (s.freeze_at < -1.5f) {
        float period = s.freeze_at < -2.5f ? 0.45f : 0.7f;
        cc.feedback = (static_cast<int>(t / period) & 1) ? 1.0f : s.feedback;
      }
      auto t0 = std::chrono::high_resolution_clock::now();
      cloud.Process(cc, ei.trigger, dl, dr, wl, wr, kCodecBlockSize);
      auto t1 = std::chrono::high_resolution_clock::now();
      t_cloud += std::chrono::duration<double>(t1 - t0).count();
      grains += cloud.active_grains();
      float ml[kCodecBlockSize], mr[kCodecBlockSize];
      for (size_t i = 0; i < kCodecBlockSize; ++i) {
        if (!(wl[i] == wl[i]) || !(wr[i] == wr[i])) nan = true;
        wet_e += wl[i] * wl[i] + wr[i] * wr[i];
        lr += wl[i] * wr[i]; ll += wl[i] * wl[i]; rr += wr[i] * wr[i];
        wet_peak = std::max(wet_peak, std::max(fabsf(wl[i]), fabsf(wr[i])));
        ml[i] = dl[i] + wl[i];
        mr[i] = dr[i] + wr[i];
        WL.push_back(wl[i]);
        WR.push_back(wr[i]);
      }
      limiter.Process(ml, mr, kCodecBlockSize);
      for (size_t i = 0; i < kCodecBlockSize; ++i) {
        mix_peak = std::max(mix_peak, std::max(fabsf(ml[i]), fabsf(mr[i])));
        L.push_back(ml[i]);
        R.push_back(mr[i]);
      }
    }
    // Clicks: 1 ms windows whose second-difference energy jumps far above
    // the recent average of the wet signal.
    int clicks = 0;
    float click_times[4] = {0, 0, 0, 0};
    {
      const size_t w = 48;
      double avg = 0;
      for (size_t k = 2; k + w < WL.size(); k += w) {
        double e = 0;
        for (size_t i = k; i < k + w; ++i) {
          double d2 = WL[i] - 2 * WL[i - 1] + WL[i - 2];
          e += d2 * d2;
        }
        e /= w;
        bool near_onset = false;
        for (size_t o : onsets) {
          if (k >= o && k < o + 1440) near_onset = true;
        }
        if (avg > 0 && e > 40 * avg && e > 1e-6 && !near_onset) {
          if (clicks < 4) click_times[clicks] = k / 48000.0f;
          ++clicks;
        }
        avg += 0.05 * (e - avg);
      }
    }
    char path[160];
    snprintf(path, sizeof(path), "build/cloud/%s.wav", s.name);
    WriteWav(path, L, R);
    snprintf(path, sizeof(path), "build/cloud/wet/%s.wav", s.name);
    WriteWav(path, WL, WR);
    double wet_rms = sqrt(wet_e / (2.0 * L.size()));
    double corr = lr / sqrt(ll * rr + 1e-12);
    bool ok = !nan && wet_rms > 0.005 && mix_peak < 0.999f;
    if (!ok) ++fails;
    printf("%-22s %6.3f %6.3f %6.3f %5.2f %6d %5.1f %7.2f %s\n", s.name,
           wet_rms, wet_peak, mix_peak, corr, clicks, grains / blocks,
           1e6 * t_cloud / blocks, ok ? "" : "FAIL");
    if (clicks) {
      printf("    clicks at");
      for (int c = 0; c < clicks && c < 4; ++c) printf(" %.3f", click_times[c]);
      printf("\n");
    }
    free(mem);
    free(cmem);
  }
  printf(fails ? "%d FAIL\n" : "ALL PASS\n", fails);
  return fails != 0;
}
