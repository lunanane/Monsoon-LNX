#!/usr/bin/env python3
"""Audio update encoder for the Clouds / Monsoon bootloader.

A Python 3 port of stm_audio_bootloader/qpsk/encoder.py (Emilie Gillet, MIT),
with the settings clouds/makefile uses: stm32f4, 48 kHz, 12000 baud,
carrier 6 kHz, packets of 256 bytes, blocks of 16 KB, app at 0x08008000.

  python tools/qpsk_encode.py build/monsoon/monsoon.bin [out.wav]

Needs numpy. The output is a 16-bit mono WAV; play it into the module's
IN L jack with the bootloader running (hold FREEZE while powering up).
"""

import struct
import sys
import zlib

import numpy as np

SAMPLE_RATE = 48000
CARRIER = 6000
BIT_RATE = 12000
PACKET_SIZE = 256
BLOCK_SIZE = 16384
APP_START = 0x08008000
SECTOR_BASES = {
    0x08000000, 0x08004000, 0x08008000, 0x0800C000, 0x08010000, 0x08020000,
    0x08040000, 0x08060000, 0x08080000, 0x080A0000, 0x080C0000, 0x080E0000,
}


class QpskEncoder:
    def __init__(self):
        assert SAMPLE_RATE % CARRIER == 0 and SAMPLE_RATE % BIT_RATE == 0
        self.sample_index = 0
        self.ratio = SAMPLE_RATE * 2 // BIT_RATE

    def _encode(self, symbols):
        symbols = np.asarray(symbols, dtype=np.int64)
        even = 2 * np.repeat(symbols % 2, self.ratio) - 1
        odd = 2 * np.repeat(symbols // 2, self.ratio) - 1
        q = even / np.sqrt(2.0)
        i = odd / np.sqrt(2.0)
        t = (np.arange(len(q)) + self.sample_index) / SAMPLE_RATE
        self.sample_index += len(q)
        phase = 2 * np.pi * CARRIER * t
        return q * np.sin(phase) + i * np.cos(phase)

    def blank(self, duration):
        return self._encode(np.zeros(int(duration * BIT_RATE / 8) * 4, int))

    def packet(self, data):
        data = data.ljust(PACKET_SIZE, b"\x00")
        crc = zlib.crc32(data) & 0xFFFFFFFF
        preamble = [0] * 8 + [0x99] * 4 + [0xCC] * 4
        crc_bytes = [crc >> 24, (crc >> 16) & 0xFF, (crc >> 8) & 0xFF,
                     crc & 0xFF]
        symbols = []
        for byte in preamble + list(data) + crc_bytes:
            symbols += [(byte >> 6) & 3, (byte >> 4) & 3, (byte >> 2) & 3,
                        byte & 3]
        return self._encode(symbols)

    def block(self, data, pause):
        if len(data) % BLOCK_SIZE:
            data += b"\xff" * (BLOCK_SIZE - len(data) % BLOCK_SIZE)
        out = [self.packet(data[o:o + PACKET_SIZE])
               for o in range(0, len(data), PACKET_SIZE)]
        out.append(self.blank(pause))
        return out


def encode(firmware):
    enc = QpskEncoder()
    chunks = [np.zeros(SAMPLE_RATE), enc.blank(1.0)]
    for x in range(0, len(firmware), BLOCK_SIZE):
        address = APP_START + x
        pause = 2.5 if address in SECTOR_BASES else 0.2
        chunks += enc.block(firmware[x:x + BLOCK_SIZE], pause)
    chunks.append(enc.blank(5.0))
    signal = np.clip(np.concatenate(chunks), -1.0, 1.0)
    return (signal * 32767).astype("<i2")


def write_wav(path, samples):
    data = samples.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<L", 36 + len(data)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<LHHLLHH", 16, 1, 1, SAMPLE_RATE,
                                      SAMPLE_RATE * 2, 2, 16))
        f.write(b"data" + struct.pack("<L", len(data)))
        f.write(data)


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    src = sys.argv[1]
    dst = sys.argv[2] if len(sys.argv) == 3 else src.replace(".bin", "") + ".wav"
    firmware = open(src, "rb").read()
    samples = encode(firmware)
    write_wav(dst, samples)
    print("%s: %d bytes -> %s (%.1f s)" % (src, len(firmware), dst,
                                           len(samples) / SAMPLE_RATE))


if __name__ == "__main__":
    main()
