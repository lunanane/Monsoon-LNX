// Monsoon-LNX: a stereo synth voice for the Jak Plugg Monsoon (12HP Clouds).
// Based on the Monsoon firmware (Clouds Parasites v2.01, Tom Burns) and the
// Mutable Instruments Clouds drivers (Emilie Gillet), MIT.

#include "clouds/drivers/codec.h"
#include "clouds/drivers/system.h"
#include "clouds/drivers/version.h"
#include "monsoon/cv_reader.h"
#include "monsoon/dsp/engine.h"
#include "monsoon/settings.h"
#include "monsoon/ui.h"

using namespace monsoon;
using namespace stmlib;

clouds::Codec codec;
CvReader cv_reader;
Engine engine;
Settings settings;
Ui ui;

// The delay lines in SRAM (96 KB), the reverb in CCM (32 KB): the CPU is the
// only one touching them, so CCM is fine.
int16_t delay_l[kDelayLength];
int16_t delay_r[kDelayLength];
uint16_t reverb_buffer[kReverbBufferSize] __attribute__ ((section (".ccmdata")));

int __errno;

extern "C" {

void NMI_Handler() { }
void HardFault_Handler() { while (1); }
void MemManage_Handler() { while (1); }
void BusFault_Handler() { while (1); }
void UsageFault_Handler() { while (1); }
void SVC_Handler() { }
void DebugMon_Handler() { }
void PendSV_Handler() { }

void SysTick_Handler() {
  ui.Poll();
}

}

void FillBuffer(clouds::Codec::Frame* input, clouds::Codec::Frame* output,
                size_t n) {
#ifdef PROFILE_LOAD
  uint32_t start = DWT->CYCCNT;
#endif
  cv_reader.Read();
  const Controls& c = cv_reader.controls();
  EngineInput in;
  in.note = c.note + 48.0f;  // 0 V = C3
  in.trigger = c.trigger | ui.ConsumeTrigger();
  in.hold = c.hold;
  in.resonance = ui.resonance();
  engine.Process(ui.live_patch(), in,
                 reinterpret_cast<const clouds::ShortFrame*>(input),
                 reinterpret_cast<clouds::ShortFrame*>(output), n);
#ifdef PROFILE_LOAD
  // Share of the time available for this block (F_CPU * n / 48 kHz cycles).
  uint32_t cycles = DWT->CYCCNT - start;
  ui.set_cpu_load(static_cast<float>(cycles) / (F_CPU / 48000.0f * n));
#endif
}

void Init() {
  clouds::System sys;
  clouds::Version version;
  sys.Init(true);
  version.Init();

  settings.Init();
  cv_reader.Init(&settings.calibration());
  engine.Init(delay_l, delay_r, reverb_buffer);
  ui.Init(&settings, &cv_reader, &engine);

  bool master = !version.revised();
  if (!codec.Init(master, 48000)) {
    ui.Panic();
  }
  if (!codec.Start(kCodecBlockSize, &FillBuffer)) {
    ui.Panic();
  }
#ifdef PROFILE_LOAD
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
#endif
  sys.StartTimers();
}

int main(void) {
  Init();
  while (1) {
    ui.DoEvents();
  }
}
