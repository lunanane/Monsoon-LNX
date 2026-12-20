# Monsoon-LNX firmware. Build from the repo root:
#   make -f monsoon/makefile TOOLCHAIN_PATH=<gcc-arm-none-eabi-10.3>/ [PROJECT_CONFIGURATION=...]
#   make -f monsoon/makefile wav    (the audio update, needs python 3 + numpy)

F_CRYSTAL      = 8000000L
F_CPU          = 168000000L
SYSCLOCK       = SYSCLK_FREQ_168MHz
FAMILY         = f4xx

APPLICATION_LARGE = TRUE
BOOTLOADER        = clouds_bootloader

UPLOAD_COMMAND  = upload_combo_jtag_erase_first

TARGET         = monsoon
PACKAGES       = monsoon \
		monsoon/dsp \
		monsoon/dsp/voices \
		plaits \
		plaits/dsp/chords \
		plaits/dsp/engine \
		plaits/dsp/engine2 \
		plaits/dsp/fm \
		plaits/dsp/physical_modelling \
		plaits/dsp/speech \
		clouds/drivers \
		stmlib/dsp \
		stmlib/utils \
		stmlib/system


# GCC 10.3 rejects two old constructs in the shared code; both flags are
# needed, so they are the default. -ffp-contract=off: no fused multiply-add,
# a VFMA takes 3 cycles on the Cortex-M4, a VMUL + VADD 2.
PROJECT_CONFIGURATION ?= -Wno-error -Wno-narrowing
override PROJECT_CONFIGURATION += -ffp-contract=off

include stmlib/makefile.inc

wav:  $(TARGET_BIN)
	python tools/qpsk_encode.py $(TARGET_BIN) $(BUILD_DIR)$(TARGET).wav
