# Hardware mod: IN LEVEL becomes resonance, the input gain is fixed

Status: **planned from the schematic (`jakplugg/Monsoon`, `eagle_export_sch.sch`), not built yet.** Check every
point marked **measure** on your board first.

## What the stock board does

- **VR1** is IN LEVEL: an ALPS 9 mm dual pot. Each gang is a variable resistor (wiper W joined to CW) in the
  feedback of one input op-amp (IC9A/B, TL072):

  ```
  IN L tip --22k (R58)--+-- IC9 -IN
                        |
                        +-- 3.3k (R47) -- VR1 gang A (CCW .. W=CW) -- IC9 OUT --> 5.6k (R53) --> codec
  ```

  The gain is −(3.3 kΩ + VR1) / 22 kΩ. The right channel is the same with R57, R46, gang B and R55.
- **The processor has no free ADC pin.**
  - PB0/ADC8 is tied to GND.
  - PC4 and PC5 (ADC14/15) drive the LED shift register.
  - Every other ADC pin already reads a control.
- **No CV jack's normalling lug (TN) is connected.** The only TN in use is IN R's, which normals IN L into both
  channels.

## The mod

1. **Fix the input gain.**
   - Desolder VR1.
   - On each gang's footprint, solder a resistor from the **CCW pad** to the **W/CW pad** (they are the same
     net). Use the solder side if that is easier.
   - Value: **18 kΩ = unity gain**, the same level in as out (3.3 k + 18 k ≈ 22 k).
   - For a hotter input, use 33 kΩ (+5 dB) or 47 kΩ (+8 dB).
   - Use the same value on both channels.
2. **Put the pot back as a plain knob.**
   - Trim or bend VR1's legs so they no longer touch their pads, and insulate them with Kapton. The panel nut
     holds the pot.
   - Use **one gang** as a voltage divider:
     - **CCW → GND** (for example a jack sleeve);
     - **CW → +12 V through a series resistor R_s**. **Measure** the gang's value R_pot, then R_s ≈ 1.4 × R_pot,
       which gives a wiper span of about 0 … +5 V. Take +12 V from the power header.
     - **W (wiper) → the TN lug of the WET CV jack**, the jack under the WET knob.
   - The second gang stays unconnected.
3. **Measure:** with no cable in the WET CV jack, check continuity from the TN lug to GND and to the tip. It
   should be open to GND and closed to the tip. This is the jack's own switch.

## Result

- **IN LEVEL** = resonance, through the WET CV input stage.
- **A cable in the WET CV jack** replaces the knob: that jack is now **RESONANCE CV**.
- **The audio inputs** come in at a fixed gain. The level into the voice is a firmware value (INPUT, FREEZE layer).

## Firmware side

- The WET CV ADC channel (`ADC_WET_CV`) reads resonance, and the WET knob stays SUB.
- **Range learning:** turn IN LEVEL fully both ways once in calibration mode. The firmware stores the minimum
  and maximum, so the exact span of R_s does not matter, as long as it stays inside the input's range.
- **Setting `RESO`:**
  - `KNOB`: this mod.
  - `FREEZE+TUNE`: an unmodded unit. Then the WET jack can be a SUB CV again.

## To confirm on the board

- [ ] the value of VR1 (R_pot) → R_s
- [ ] the +12 V and GND points chosen
- [ ] the TN lug of the WET CV jack is free (step 3)
- [ ] the input range of the WET CV stage (0 … +5 V or ±5 V); the firmware probe build (DESIGN 5.1) shows it
