// Host render of the whole engine: each voice plays a short pattern through
// the envelope, filter, sends and limiter. Writes build/test/engine_<n>.wav and
// checks for NaN, silence and clipping; prints the host time per block.
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <chrono>
#include <vector>
#include <new>
#include "monsoon/dsp/engine.h"
#include "monsoon/dsp/voices/bank.h"
#include "monsoon/settings.h"
#include "test/wav.h"

using namespace monsoon;

static int16_t cloud_buffer[kCloudBufferAlloc];
static uint16_t reverb_buffer[kReverbBufferSize];

// SUB and NOISE swept slowly over their whole range on a held note, voice
// level 0 (TIMBRE/COLOR untouched, the filter open, no cloud): no NaN, no
// click (sample-to-sample jump), peak in range. Writes the sweeps as WAVs.
static int SweepSubAndNoise() {
  int fails = 0;
  for (int which = 0; which < 2; ++which) {
    for (float note : { 36.0f, 60.0f }) {
      // Two engines: the sweep and the same patch without SUB / NOISE; the
      // difference is the sub (or the noise) alone, whatever the voice does.
      // They share the cloud buffers, unused here (send 0).
      void* mem = calloc(1, sizeof(Engine));
      Engine& engine = *new (mem) Engine();
      engine.Init(cloud_buffer, reverb_buffer);
      void* mem0 = calloc(1, sizeof(Engine));
      Engine& engine0 = *new (mem0) Engine();
      engine0.Init(cloud_buffer, reverb_buffer);
      Patch patch;
      InitPatch(&patch);
      patch.voice = VOICE_PLINKY;
      LoadVoiceDefaults(&patch, VOICE_PLINKY);
      // Cutoff mid-way: wide open, the ladder's nonlinearity at the saw edges
      // makes the two renders diverge, which would read as clicks that are
      // not in the sub.
      patch.p[P_CUTOFF] = 0.4f;
      patch.p[P_ENV_DEPTH] = 0.00f;
      patch.p[P_CLOUD_SEND] = 0.0f;
      std::vector<float> L, R;
      clouds::ShortFrame in[kCodecBlockSize] = {};
      clouds::ShortFrame out[kCodecBlockSize];
      clouds::ShortFrame out0[kCodecBlockSize];
      const int blocks = 48000 * 8 / kCodecBlockSize;
      float peak = 0, jump = 0, prev = 0;
      bool nan = false;
      for (int b = 0; b < blocks; ++b) {
        float k = b / (float)(blocks - 1);
        patch.p[P_SUB] = which == 0 ? k : 0.0f;
        patch.p[P_NOISE] = which == 1 ? k : 0.0f;
        EngineInput ei;
        ei.note = note;
        ei.trigger = b == 0;
        ei.hold = true;  // held at the peak: the VCA stays open for the sweep
        ei.gate = true;
        ei.resonance = 0.0f;
        engine.Process(patch, ei, in, out, kCodecBlockSize);
        Patch quiet = patch;
        quiet.p[P_SUB] = quiet.p[P_NOISE] = 0.0f;
        engine0.Process(quiet, ei, in, out0, kCodecBlockSize);
        for (size_t i = 0; i < kCodecBlockSize; ++i) {
          float l = (out[i].l - out0[i].l) / 32768.0f;
          float r = (out[i].r - out0[i].r) / 32768.0f;
          if (!(l == l)) nan = true;
          peak = fmaxf(peak, fmaxf(fabsf(l), fabsf(r)));
          if (b > 100 && which == 0) jump = fmaxf(jump, fabsf(l - prev));
          prev = l;
          L.push_back(l); R.push_back(r);
        }
      }
      free(mem0);
      char path[128];
      snprintf(path, sizeof(path), "build/test/sweep_%s_%d.wav", which ? "noise" : "sub", (int)note);
      WriteWav(path, L, R);
      free(mem);
      // A sine at most 0.8 high moves less than 0.02 a sample below 200 Hz.
      bool ok = !nan && peak < 1.2f && (which == 1 || jump < 0.03f);
      if (!ok) ++fails;
      printf("%s sweep %-5s note %2.0f peak %.3f max jump %.3f\n", ok ? "PASS" : "FAIL",
             which ? "noise" : "sub", note, peak, jump);
    }
  }
  return fails;
}

int main(int argc, char** argv) {
  static const float notes[] = { 36, 48, 43, 55, 36, 60, 46, 41 };
  int fails = 0;
  int first = argc > 1 ? atoi(argv[1]) : 0;
  for (int vv = 0; vv < kNumVoices; ++vv) {
    int v = (vv + first) % kNumVoices;
    // Zeroed memory, like a global on the device (Oliverb relies on it).
    void* mem = calloc(1, sizeof(Engine));
    Engine& engine = *new (mem) Engine();
    engine.Init(cloud_buffer, reverb_buffer);
    Patch patch;
    InitPatch(&patch);
    patch.voice = v;
    {
      LoadVoiceDefaults(&patch, v);
    }
    patch.p[P_CUTOFF] = 0.45f;
    patch.p[P_ENV_DEPTH] = 0.45f;
    patch.p[P_ENVELOPE] = 0.25f;
    patch.p[P_CLOUD_SEND] = 0.5f;
    patch.p[P_CLOUD_MOOD] = (v % 8) / 7.0f;  // every voice another mood
    patch.p[P_SUB] = 0.3f;
    std::vector<float> L, R;
    clouds::ShortFrame in[kCodecBlockSize] = {};
    clouds::ShortFrame out[kCodecBlockSize];
    const int blocks = 48000 * 5 / kCodecBlockSize;
    double t_total = 0;
    float peak = 0; bool nan = false; double energy = 0;
    for (int b = 0; b < blocks; ++b) {
      EngineInput ei;
      int step = b / (48000 / 4 / kCodecBlockSize);  // 4 notes per second
      ei.note = step < 16 ? notes[step % 8] : 48;
      ei.trigger = step < 16 && (b % (48000 / 4 / kCodecBlockSize)) == 0;
      ei.hold = false;
      ei.gate = step < 16 && (b % (48000 / 4 / kCodecBlockSize)) < 60;
      ei.resonance = 0.4f;
      // Sweep the voice's first parameter (the DENSITY fader) over the pattern.
      patch.p[P_VOICE_1] = (b % 4000) / 4000.0f;
      auto t0 = std::chrono::high_resolution_clock::now();
      engine.Process(patch, ei, in, out, kCodecBlockSize);
      auto t1 = std::chrono::high_resolution_clock::now();
      t_total += std::chrono::duration<double>(t1 - t0).count();
      for (size_t i = 0; i < kCodecBlockSize; ++i) {
        float l = out[i].l / 32768.0f, r = out[i].r / 32768.0f;
        if (!(l == l) || !(r == r)) nan = true;
        peak = fmaxf(peak, fmaxf(fabsf(l), fabsf(r)));
        energy += l * l;
        L.push_back(l); R.push_back(r);
      }
    }
    char path[128];
    snprintf(path, sizeof(path), "build/test/engine_%d_%s.wav", v, GetVoiceName(v));
    WriteWav(path, L, R);
    free(mem);
    double rms = sqrt(energy / L.size());
    bool ok = !nan && rms > 0.01 && peak < 0.999f;
    if (!ok) ++fails;
    printf("%s %-12s peak %.3f rms %.3f host %.1f us/block\n", ok ? "PASS" : "FAIL",
           GetVoiceName(v), peak, rms, 1e6 * t_total / blocks);
  }
  fails += SweepSubAndNoise();
  printf(fails ? "%d FAIL\n" : "ALL PASS\n", fails);
  return fails != 0;
}
