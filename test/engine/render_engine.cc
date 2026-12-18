// Host render of the whole engine: each voice plays a short pattern through
// the envelope, filter, sends and limiter. Writes build/test/engine_<n>.wav and
// checks for NaN, silence and clipping; prints the host time per block.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <chrono>
#include <vector>
#include <new>
#include "monsoon/dsp/engine.h"
#include "monsoon/dsp/voices/bank.h"
#include "test/wav.h"

using namespace monsoon;

static int16_t cloud_buffer[kCloudBufferAlloc];
static uint16_t reverb_buffer[kReverbBufferSize];

int main(int argc, char** argv) {
  static const char* names[] = { "plinky", "moog", "acid", "unison", "trio",
    "phase", "supersaw", "strings", "give", "lofi" };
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
    patch.p[P_CUTOFF] = 0.45f;
    patch.p[P_ENV_DEPTH] = 0.8f;
    patch.p[P_DECAY] = 0.45f;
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
      ei.resonance = 0.4f;
      // Sweep the timbre/color over the pattern.
      patch.p[P_TIMBRE] = (b % 4000) / 4000.0f;
      patch.p[P_COLOR] = 0.5f;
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
    snprintf(path, sizeof(path), "build/test/engine_%d_%s.wav", v, names[v]);
    WriteWav(path, L, R);
    free(mem);
    double rms = sqrt(energy / L.size());
    bool ok = !nan && rms > 0.01 && peak < 0.999f;
    if (!ok) ++fails;
    printf("%s %-9s peak %.3f rms %.3f host %.1f us/block\n", ok ? "PASS" : "FAIL",
           names[v], peak, rms, 1e6 * t_total / blocks);
  }
  printf(fails ? "%d FAIL\n" : "ALL PASS\n", fails);
  return fails != 0;
}
