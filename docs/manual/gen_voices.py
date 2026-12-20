"""Writes docs/manual/voices.html (chapter 7 of the manual) from the tables
below. They mirror the header comments of monsoon/dsp/voices/*.h; edit both."""
import html, os

from panel import panel_svg, LAYER_COLOURS

SLOTS = ["TUNE", "POSITION", "DENSITY", "SIZE", "TEXTURE", "FBK", "RVB"]

# name, what, TIMBRE, COLOR, [x0..x6 as (name, range, default text, what)]
MONSOON = [
 ("PLINKY", "saw pairs, pulse and 17 wavetables, natively stereo (after the Plinky synth)",
  "shape: saws → pulse (PWM) → 17 wavetables", "detune, then the right pair's interval (unison, 5th, octave)",
  [("INTERVAL", "−12..+12 st, stepped", "0", "the right pair's interval, added to COLOR's own"),
   ("SHAPE LFO depth", "0..1", "0", "scans the shape: ±8 wavetables, the pulse width or the saw detune"),
   ("SHAPE LFO rate", "0.02..5 Hz", "0.32 Hz", ""),
   ("WIDTH", "mono .. hard L/R", "Plinky 60", "stereo width of the two pairs"),
   ("DRIFT", "0..±0.25 st", "0", "slow analog wander, separate left and right"),
   ("PHASE RESET", "off / on", "off", "a trigger restarts the oscillators and the LFO"),
   ("LFO wave", "sine → triangle → smooth random", "sine", "")]),
 ("MOOG", "two oscillators, saw to pulse, detune or hard sync (Minimoog-style)",
  "shape: saw → square → narrow pulse", "osc 2: detune 0..14 cents; upper half: hard sync sweep",
  [("OSC 2 COARSE", "−12..+12 st", "0", "transposes osc 2 (in sync: the sync ratio)"),
   ("OSC MIX", "osc 1 / both / osc 2", "both", ""),
   ("PWM DEPTH", "0..±45 %", "0", "LFO on the pulse width"),
   ("PWM RATE", "0.05..8 Hz", "0.6 Hz", ""),
   ("STEREO", "mono .. hard split", "60 / 40", "osc 1 left, osc 2 right"),
   ("DRIFT", "0..±0.25 st", "0", "per oscillator"),
   ("SQUARE SUB", "0..full", "0", "band-limited square one octave below")]),
 ("ACID", "one oscillator, saw to square, with a 303-style accent",
  "wave: saw → square", "accent depth",
  [("ACCENT DECAY", "30..600 ms", "150 ms", ""),
   ("ACCENT CHANCE", "0..100 %", "100 %", "how often a note is accented: random accents"),
   ("PULSE WIDTH", "5..95 %", "50 %", "width of the square part"),
   ("SQUARE SUB", "0..full", "0", "one octave below"),
   ("DRIFT", "0..±0.25 st", "0", ""),
   ("ACCENT BITE", "0..100 %", "40 %", "how far an accent pushes the wave toward the pulse"),
   ("ACCENT LEVEL", "0..+50 %", "+25 %", "the accent's level boost")]),
 ("UNISON", "7 detuned saws (supersaw / reese), natively stereo",
  "spread 0..±50 cents", "stereo width",
  [("SAW COUNT", "1..7, crossfaded", "7", "the level stays even"),
   ("SPREAD CURVE", "bunched centre / linear / bunched edges", "linear", ""),
   ("CENTRE LEVEL", "0..×2", "×1", "the middle saw against the others"),
   ("DRIFT", "0..±0.25 st", "0", "per saw"),
   ("PHASE RESET", "free .. aligned on each trigger", "free", "aligned = a punchy attack"),
   ("SQUARE SUB", "0..full", "0", "one octave below"),
   ("OCTAVE SAWS", "0..1", "0", "four of the saws fade up an octave")]),
 ("TRIO", "three oscillators with one wave morph, detune and sync",
  "wave: triangle → saw → square → 10 % pulse", "detune; upper half: osc 2 hard sync 0..+24 st",
  [("OSC 3 INTERVAL", "−24..+24 st, stepped", "0", ""),
   ("RING MOD", "0..1", "0", "osc 2 becomes osc 1 × osc 2"),
   ("OSC 2 LEVEL", "0..1", "1", ""),
   ("OSC 3 LEVEL", "0..1", "1", ""),
   ("STEREO", "mono .. hard", "0.3", ""),
   ("DRIFT", "0..±0.3 st", "0", "per oscillator"),
   ("OSC 2 INTERVAL", "−24..+24 st, stepped", "0", "in sync: added to the sync interval")]),
 ("PHASE", "Casio CZ-style phase distortion, 8 waves, a second line and ring",
  "DCW: the distortion amount", "wave (8 steps): saw, square, pulse, double sine, saw-pulse, 3 resonant",
  [("LINE 2 TUNE", "0..+24 st (fine at the bottom)", "10 cents", ""),
   ("LINE 2 LEVEL", "0..1", "0", ""),
   ("RING", "0..1", "0", "line 1 × line 2"),
   ("DCW ENV AMOUNT", "0..1", "0.7", "how bright each note starts"),
   ("DCW ENV DECAY", "50 ms..3 s", "0.4 s", ""),
   ("LINE SPLIT", "0..1", "0", "line 1 left, line 2 right: stereo PHASE"),
   ("DRIFT", "0..±0.3 st", "0", "per line")]),
 ("SUPERSAW", "JP-8000-style super saw, 7 saws, natively stereo",
  "detune (JP-8000 curve)", "mix: centre saw ↔ side saws",
  [("SQUARE SUB", "0..1", "0", "one octave below"),
   ("HP TRACKING", "0..1", "1", "the JP-8000's high-pass at the pitch; 0 = full bass"),
   ("PHASE RESET", "free .. aligned", "free", "restart the saws on each trigger"),
   ("STEREO", "mono .. hard", "0.75", ""),
   ("DRIFT", "0..±0.3 st", "0", "per saw"),
   ("OCTAVE", "0..1", "0", "four saws fade up an octave"),
   ("DETUNE LFO", "0..±50 %", "0", "a slow 0.3 Hz movement of the detune")]),
 ("STRINGS", "string machine: 16', 8', 4' saws and a 3-tap ensemble",
  "registers: dark cello → violins", "ensemble depth: solo → wide chorus",
  [("OCTAVE (16')", "0..×2", "×1", "the 16' register under the others"),
   ("BRIGHT", "−24..+24 st", "0", "the brightness low-pass"),
   ("VIBRATO", "0..±50 cents", "0", "starts 250 ms after a note, fades in"),
   ("VIBRATO RATE", "1..12 Hz", "5.5 Hz", ""),
   ("BOW", "0..1", "0", "each note starts flat and dark and settles (0.5 = the original)"),
   ("SHELF", "0..+6 dB", "+4 dB", "the high shelf above 3 kHz"),
   ("ENSEMBLE RATE", "×0.35..×2.8", "×1", "speed of the chorus")]),
 ("GIVE", "FM bass: triangle ↔ saw with PWM, through-zero FM, square subs",
  "FM amount", "wave: triangle+PWM → triangle → saw → saw+PWM",
  [("FM ENV DECAY", "31 ms..2 s", "0.25 s", "how fast the growl settles"),
   ("FM ENV AMOUNT", "0..1", "0.5", "0 = constant FM, 1 = settles to the pure wave"),
   ("FM RATIO", "0.5, 1, 1.5, 2, 3, 4", "1:1", ""),
   ("PWM RATE", "0.05..12.8 Hz", "0.8 Hz", ""),
   ("PWM DEPTH", "0..×2", "×1", ""),
   ("SQUARE SUBS", "−1, then −2, then −3 oct", "0", "the original GIVE subs"),
   ("DRIFT", "0..±0.25 st", "0", "")]),
 ("LOFI", "chip voice: pulses, 4-bit triangle and saw, wave-RAM, LFSR noise",
  "wave (12 steps): 4 pulses, tri, saw, 4 wave-RAM, 2 noises", "crush: bits and sample rate",
  [("PITCH SWEEP", "fall ← off → rise", "off", "restarts on each note"),
   ("VIBRATO", "0..±1 st", "0", ""),
   ("LFO RATE", "0.5..20 Hz", "5.5 Hz", "vibrato and duty LFO"),
   ("OCTAVE", "−2..+2", "0", ""),
   ("ARP", "off, oct, 5th, maj, min, sus4, maj7, min7, dom7, dim, maj+oct, min+oct", "off", "a chip arpeggio of the note"),
   ("ARP RATE", "4..50 Hz", "14 Hz", ""),
   ("DUTY LFO", "0..±12/32", "0", "pulse waves only")]),
]

# name, what, HARMONICS, TIMBRE, COLOR (morph), AUX
PLAITS = [
 ("VA-VCF", "virtual analog with a resonant filter", "resonance + slope (24 dB ↔ 12 dB)", "cutoff", "saw → square → pulse, sub at both ends", "high-pass"),
 ("PD", "phase distortion", "modulator ratio", "distortion amount", "asymmetry (pulse width)", "unsynced variant"),
 ("SIX-OP", "DX7-style 6-operator FM, 96 built-in patches", "patch (1..96)", "brightness", "envelope and LFO time-stretch", "same as OUT"),
 ("TERRAIN", "wave terrain synthesis", "terrain (8, crossfaded)", "orbit radius", "orbit offset", "phase-modulated sine"),
 ("STR-MACH", "string machine with chords", "chord", "low-pass + ensemble", "registration", "voices split L/R"),
 ("CHIP", "chiptune with arpeggios", "chord", "arpeggio pattern and range (steps on each note)", "pulse width", "bass"),
 ("VA", "two virtual analog oscillators", "detune", "pulse → square → sync formants", "triangle → saw → notched", "sync pair"),
 ("WSHAPE", "waveshaper and wavefolder", "waveshaper curve", "fold amount", "asymmetry", "another folder"),
 ("FM", "two-operator FM", "ratio", "index", "feedback (left: self, right: chaotic)", "sub"),
 ("GRAIN", "granular formants", "formant ratio", "formant frequency", "formant width and shape", "windowed sines"),
 ("ADDITIVE", "harmonic oscillator", "number of bumps", "loudest harmonic", "bump shape", "organ drawbars"),
 ("WAVETABLE", "wavetable grid", "bank (4 smooth, 4 stepped)", "row", "column", "5-bit lo-fi"),
 ("CHORDS", "chord engine", "chord type", "inversion and transposition", "organ → wavetable", "root only"),
 ("SPEECH", "vowels, SAM and LPC words", "formants → SAM → LPC vowels → words", "species", "phoneme / word segment", "raw excitation"),
 ("SWARM", "8 sawtooth swarm", "pitch randomisation", "density", "grain duration and overlap", "sine swarm"),
 ("NOISE", "filtered clocked noise", "LP → BP → HP", "clock frequency", "resonance", "dual band-pass"),
 ("PARTICLE", "dust through resonators", "frequency randomisation", "density", "all-pass reverb → resonant band-pass", "raw dust"),
 ("STRING", "inharmonic plucked strings", "inharmonicity, material", "brightness, dust", "decay", "exciter"),
 ("MODAL", "modal resonator (bells, bars, plates)", "inharmonicity, material", "brightness, dust", "decay", "exciter"),
 ("KICK", "analog bass drum", "attack and overdrive", "brightness", "decay", "808 kick"),
 ("SNARE", "analog snare", "tone ↔ noise", "drum modes", "decay", "808 snare"),
 ("HI-HAT", "analog hi-hat", "metal ↔ noise", "high-pass cutoff", "decay", "808 hat"),
]

CONTROL = ["TUNE", "POSITION", "DENSITY", "SIZE", "TEXTURE", "FBK", "RVB"]
STEREO_START = {"PD", "TERRAIN", "STR-MACH", "WSHAPE", "SWARM"}
PLAITS_NOTES = {
    "SIX-OP": "P1 picks one of 96 DX7 patches. It sustains while TRIG is high.",
    "CHIP": "P3 (TIMBRE ENV) picks the envelope shape instead.",
    "SPEECH": "P2 is the intonation, P4 the speed. Words play on each trigger.",
    "STRING": "Struck by each trigger; has its own decay.",
    "MODAL": "Struck by each trigger; has its own decay.",
    "KICK": "Its own envelope; P7 (accent) is the strike.",
    "SNARE": "Its own envelope; P7 (accent) is the strike.",
    "HI-HAT": "Its own envelope; P7 (accent) is the strike.",
}


def led(i):
    bank = (i >> 2) & 3
    c = ["g", "y", "r", "rg"][bank]
    dots = "".join(f'<i class="led{" " + c if k == (i & 3) else ""}"></i>' for k in range(4))
    return f'<span class="ledrow">{dots}</span>'


def e(s):
    return html.escape(s)


R = LAYER_COLOURS["VOICE"]
locator = panel_svg({"TUNE": ["P1"], "POSITION": ["P2"], "DENSITY": ["P3"], "SIZE": ["P4"],
                     "TEXTURE": ["P5"], "WET": ["TIMBRE"], "STER": ["COLOR"], "FBK": ["P6"], "RVB": ["P7"]},
                    R, held=("SAVE",), crop=(22, 371), title="hold SAVE")

out = []
out.append('<h2 class="page">7. The 32 voices and their parameters</h2>')
out.append('<div class="vlist"><div><p>Hold <span class="k">SAVE</span> and move a control to edit the <b>selected voice</b>. '
           'WET and STER are its <b>TIMBRE</b> and <b>COLOR</b> (also on DISP + WET / STER). The other seven controls are '
           'the voice\'s own parameters <b>P1 to P7</b>, always on the same controls (drawing). What they do depends on the voice: '
           'each voice has its table below. Selecting a <i>different</i> voice loads that voice\'s stock P1–P7; a preset '
           'keeps whatever you set.</p>')
out.append('<table><tr><th>#</th><th>Voice</th><th>LEDs</th><th>#</th><th>Voice</th><th>LEDs, blinking</th></tr>')
names = [v[0] for v in MONSOON] + [p[0] for p in PLAITS]
for r in range(16):
    a, b = r, r + 16
    out.append(f'<tr><td>{a+1}</td><td>{e(names[a])}</td><td>{led(a)}</td>'
               f'<td>{b+1}</td><td>{e(names[b])}</td><td>{led(b)}</td></tr>')
out.append('</table><p class="small">1–10: Monsoon voices. 11–32: the Plaits engines. Every voice is only the sound source: '
           'the shared engine (sub, noise, drive, filter, envelope, VCA, cloud) follows all of them.</p></div>')
out.append(f'<div class="pnl">{locator}<p class="cap">P1–P7, TIMBRE and COLOR on the panel (hold SAVE).</p></div></div>')

out.append('<h3 class="page">Monsoon voices (1–10)</h3>')
out.append('<p class="small">Columns: the parameter, its control in the VOICE layer, its name, the stock setting, then the range and what it does. '
           'DRIFT, LFO and SQUARE SUB feel the same on every voice that has them.</p>')
for n, (name, what, tim, col, xs) in enumerate(MONSOON):
    out.append(f'<div class="voice"><h3>{n+1}. {e(name)}</h3><p class="what">{e(what)}</p><table class="vt">')
    out.append('<tr><th>Param</th><th>Control</th><th>Name</th><th>Stock</th><th>Range · what it does</th></tr>')
    out.append(f'<tr><td>TIMBRE</td><td>WET</td><td>TIMBRE</td><td></td><td>{e(tim)}</td></tr>')
    out.append(f'<tr><td>COLOR</td><td>STER</td><td>COLOR</td><td></td><td>{e(col)}</td></tr>')
    for i, (xn, rng, dflt, w) in enumerate(xs):
        desc = e(rng) + (" · " + e(w) if w else "")
        out.append(f'<tr><td>P{i+1}</td><td>{CONTROL[i]}</td><td>{e(xn)}</td><td>{e(dflt)}</td><td>{desc}</td></tr>')
    out.append('</table></div>')

out.append('<h3 class="page">Plaits voices (11–32)</h3>')
out.append('<p>The 22 engines of Mutable Instruments Plaits (version 1.2), each a voice of its own. P2 to P7 do the same on every engine:</p>')
out.append('<table class="vt"><tr><th>Param</th><th>Control</th><th>Name</th><th>Stock</th><th>What it does</th></tr>'
           '<tr><td>P2</td><td>POSITION</td><td>FM ENV</td><td>centre</td><td>pitch modulation by Plaits\' internal decay envelope, bipolar (centre = none)</td></tr>'
           '<tr><td>P3</td><td>DENSITY</td><td>TIMBRE ENV</td><td>centre</td><td>the same envelope on TIMBRE, bipolar</td></tr>'
           '<tr><td>P4</td><td>SIZE</td><td>MORPH ENV</td><td>centre</td><td>the same envelope on COLOR (MORPH), bipolar</td></tr>'
           '<tr><td>P5</td><td>TEXTURE</td><td>ENV DECAY</td><td>centre</td><td>decay time of that internal envelope</td></tr>'
           '<tr><td>P6</td><td>FBK</td><td>OUT / AUX</td><td>left</td><td>left: OUT on both sides · centre: OUT left, AUX right (stereo) · right: AUX on both</td></tr>'
           '<tr><td>P7</td><td>RVB</td><td>ACCENT</td><td>0.8</td><td>level, and strike strength on the percussive engines</td></tr></table>')
out.append('<p class="small">TIMBRE, COLOR and P1 change meaning per engine: the cards below, which also say what AUX (the second output, heard with P6) is. '
           'Plaits\' low-pass gate is not used: Monsoon\'s filter, envelope and VCA follow every engine (FREEZE + WET = LPG for that sound). '
           'PD, TERRAIN, STR-MACH, WSHAPE and SWARM start in stereo (P6 at the centre).</p>')
out.append('<div class="cards">')
for n, (name, what, h, t, m, a) in enumerate(PLAITS):
    note = PLAITS_NOTES.get(name, "")
    if name in STEREO_START:
        note = (note + " " if note else "") + "Starts in stereo."
    out.append(f'<div class="card"><h4>{n+11}. {e(name)} <span class="small" style="font-weight:400">{e(what)}</span></h4><table>'
               f'<tr><td>TIMBRE</td><td>{e(t)}</td></tr>'
               f'<tr><td>COLOR</td><td>{e(m)}</td></tr>'
               f'<tr><td>P1</td><td>{e(h)}</td></tr>'
               f'<tr><td>AUX</td><td>{e(a)}</td></tr></table>'
               + (f'<p class="small" style="margin:0.5mm 0">{e(note)}</p>' if note else '') + '</div>')
out.append('</div>')

path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "voices.html")
open(path, "w", encoding="utf-8").write("\n".join(out) + "\n")
print("wrote", path)
