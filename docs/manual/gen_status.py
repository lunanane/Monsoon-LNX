"""Builds docs/Monsoon-LNX_status.pdf (and build/manual/status.html, the
artifact page): where the firmware stands, for checking against the intended
design. Not the manual. Mirrors monsoon/ui.cc (kLayerMap), monsoon/patch.h and
monsoon/dsp/voices/bank.cc as of 20 Dec 2026.

    python docs/manual/gen_status.py
"""
import os
import subprocess

from panel import panel_svg, LAYER_COLOURS

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
G, Y, K = (LAYER_COLOURS[k] for k in ("DISP", "FREEZE", "PLAY"))

BUILT = '<span class="st b">BUILT</span>'
PLAN = '<span class="st p">PLANNED</span>'
OPEN = '<span class="st o">OPEN</span>'

PLAY = {
    "TUNE": ["CUTOFF", "LP24, key-tracked"],
    "POSITION": ["ENVELOPE", "FINE: MRPH / time"],
    "DENSITY": ["VOICE 1", "per voice"],
    "SIZE": ["CLOUD SEND"],
    "TEXTURE": ["MOOD"],
    "WET": ["SUB"],
    "STER": ["NOISE"],
    "FBK": ["GLIDE"],
    "RVB": ["ENV DEPTH", "0..+8 oct"],
    "DISP": ["voice −"],
    "SAVE": ["voice +"],
    "FREEZE": ["tap: trigger"],
}
PLAY_JACKS = {
    "V/OCT": "pitch", "TRIG": "trig", "FREEZE jack": "HOLD",
    "WET CV": "PRESET", "STER CV": "noise", "FBK CV": "glide", "RVB CV": "env",
    "POSITION CV": "env", "DENSITY CV": "voice1", "SIZE CV": "send", "TEXTURE CV": "mood",
    "IN L": "in", "IN R": "in", "OUT L": "out", "OUT R": "out",
}
DISP = {
    "TUNE": ["JITR", "per strike"],
    "SIZE": ["REVERB HP", "off · 50 Hz → 800 Hz"],
    "WET": ["ASYM", "AMOD amount"],
    "STER": ["DRIVE+WIDTH", "one control"],
}
FREEZE = {
    "TUNE": ["RESONANCE"],
    "WET": ["VOICE 2"],
    "STER": ["VOICE 3"],
    "FBK": ["VOICE 4"],
    "RVB": ["VOICE 5"],
    "DISP": ["tap: ENV +"],
    "SAVE": ["tap: AMOD +"],
}


def table(rows, head):
    t = ['<table><tr>' + "".join(f'<th>{h}</th>' for h in head) + '</tr>']
    for r in rows:
        t.append('<tr>' + "".join(f'<td>{c}</td>' for c in r) + '</tr>')
    t.append('</table>')
    return "".join(t)


def layer(title, intro, svg, side, first=False):
    return (f'<div class="layerpage{" first" if first else ""}"><h2>{title}</h2><p>{intro}</p>'
            f'<div class="layer"><div class="pnl">{svg}</div><div class="side">{side}</div></div></div>')


h = []
h.append('<h1>Monsoon-LNX: where it stands</h1>')
h.append('<div class="lede">A snapshot of the firmware on 20 December 2026, so you can check it against what you have in mind. '
         'Every line has a status: ' + BUILT + ' = in the code (the sound parts are tested on the computer), ' + PLAN + ' = agreed but not written yet, '
         + OPEN + ' = waiting for your decision. Nothing here has been tried on the module yet.</div>')

h.append('<h2>Summary</h2>')
h.append(table([
    [BUILT, 'Three layers: <b>PLAY</b> (no button), <b>DISP</b> held, <b>FREEZE</b> held.'],
    [BUILT, '26 voices: PLINKY, MOOG, UNISON, GIVE + the 22 Plaits engines.'],
    [BUILT, 'Envelope = one fader (POSITION) as MicroBraids FINE: the MRPH 9-state morph, or the time scale of the 15 shapes. '
            'JITR, AMOD and ASYM as in MicroBraids. ENV DEPTH unipolar.'],
    [BUILT, 'Up to 5 voice parameters: the DENSITY fader, then WET, STER, FBK and RVB with FREEZE held (page 4).'],
    [BUILT, '<b>Resonance on FREEZE + TUNE.</b> No hardware mod; the IN LEVEL knob does nothing.'],
    [BUILT, 'Alt controls edit <b>incrementally</b> from the stored value; the 4 LEDs show the value in 12 steps.'],
    [BUILT, 'Reverb high-pass on DISP + SIZE (reverb tail only).'],
    [BUILT, 'Cloud grain size, density, feedback and scatter fixed at 0.5: the settings from the renders artifact. MOOD stays.'],
    [BUILT, '<b>Preset CV on the WET jack</b>: slots hold only the voice and its parameters; CV recall glides over 8 s (page 5). '
            'The panel logic is not tested on the computer; it needs a try on the module.'],
    [OPEN, 'Freezing the cloud can no longer be reached (page 5).'],
], ("", "")))

h.append(layer('PLAY: no button held',
               'What the printed controls do. The blue words above the jacks are the jack functions.',
               panel_svg(PLAY, K, jack_labels=PLAY_JACKS, title="PLAY"),
               table([
                   ["TUNE", "Cutoff, LP24 ladder, follows the keyboard."],
                   ["IN LEVEL", "Nothing (no hardware mod)."],
                   ["POSITION", "Envelope FINE: walks the MRPH states, or sets T for a shape envelope."],
                   ["DENSITY", "Voice parameter 1."],
                   ["SIZE", "Cloud send."],
                   ["TEXTURE", "MOOD, the cloud's character."],
                   ["WET / STER", "Sub / noise."],
                   ["FBK", "Glide."],
                   ["RVB", "ENV DEPTH: envelope → cutoff, 0 to +8 octaves."],
                   ["tap DISP / SAVE", "Voice −/+, tap FREEZE = OK."],
                   ["tap FREEZE", "Manual trigger."],
               ], ("Control", "Function")) +
               '<h4>Jacks</h4>' +
               table([
                   ["V/OCT, TRIG", "Pitch; trigger + gate."],
                   ["FREEZE jack", "HOLD: the envelope waits at the attack peak."],
                   ["WET jack", "<b>Preset CV</b> (page 5)."],
                   ["other CV jacks", "Added to their control's PLAY function."],
                   ["IN L / R", "Into the filter at fixed level."],
               ], ("Jack", "Function")), first=True))

h.append(layer('DISP held: envelope extras and output',
               'Four controls only. The other five do nothing while DISP is held.',
               panel_svg(DISP, G, held=("DISP",), title="hold DISP"),
               table([
                   ["TUNE", "<b>JITR</b>: per-strike jitter as in MicroBraids (in MRPH weighted by the morph's jitter zone)."],
                   ["WET", "<b>ASYM</b>: the amount of the selected AMOD mode (0 = plain)."],
                   ["STER", "<b>DRIVE + WIDTH</b> together: drive into the filter and stereo width 100 → 200 %."],
                   ["SIZE", "<b>Reverb high-pass</b>: bottom = off, it fades in over the first 10 %, then the corner goes 50 Hz → 800 Hz. "
                            "Only the reverb tail."],
               ], ("Control", "Function"))))

h.append(layer('FREEZE held: resonance and voice parameters',
               'TUNE is resonance; the four small knobs are voice parameters 2 to 5. '
               'Holding FREEZE and tapping DISP or SAVE steps the envelope or the AMOD mode.',
               panel_svg(FREEZE, Y, held=("FREEZE",), tapped=("DISP", "SAVE"), title="hold FREEZE"),
               table([
                   ["TUNE", "<b>Resonance</b>."],
                   ["WET / STER / FBK / RVB", "Voice parameters 2 / 3 / 4 / 5 (page 4)."],
                   ["DENSITY", "Nothing."],
                   ["+ tap DISP", "Next envelope: MRPH + 15 shapes, wraps around. Heard at once; stored when FREEZE is released."],
                   ["+ tap SAVE", "Next AMOD mode (9)."],
                   ["hold 0.6 s", "Shows the current envelope."],
               ], ("Control", "Function"))))

V = [
    ["PLINKY", "shape: pulse → wavetables", "detune → interval", "interval −12…+12", "width", "—"],
    ["MOOG", "saw → pulse", "detune → sync", "square sub", "osc 2 coarse", "osc mix"],
    ["UNISON", "spread; octave saws fade in over the top half", "square sub", "saw count", "spread curve", "width"],
    ["GIVE", "FM", "wave", "subs", "FM envelope amount", "—"],
    ["Plaits (all 22)", "HARMONICS", "TIMBRE", "MORPH", "OUT ↔ AUX", "—"],
]
names = ["plinky", "moog", "unison", "give", "vcf", "pdist", "sixop", "terrain", "strmach", "chip",
         "va", "wshape", "fm2", "grain", "additive", "wavetbl", "chords", "speech",
         "swarm", "noise", "particle", "string", "modal", "kick", "snare", "hihat"]
h.append('<div class="layerpage"><h2>Voice parameters</h2>'
         '<p>Parameter 1 is the DENSITY fader; 2 to 5 are the small knobs with FREEZE held. '
         'A “—” slot does nothing. What a voice has but is not listed stays at its stock setting '
         '(PLINKY: shape LFO, phase reset, drift; MOOG: stereo, PWM, drift; UNISON: centre level, phase reset, drift; '
         'GIVE: FM envelope decay, FM ratio, PWM, drift). Picking a different voice loads its default parameters.</p>' +
         table(V, ("Voice", "1: DENSITY", "2: WET", "3: STER", "4: FBK", "5: RVB")) +
         '<h4>Voice order (tap DISP / SAVE)</h4><p class="small">' +
         " · ".join(f'{i + 1} {n}' for i, n in enumerate(names)) +
         '<br>The LEDs show the number; from 17 on they blink.</p>'
         '<h4>Envelope</h4>' +
         table([
             ["POSITION", "FINE. With MRPH: the 9 states from strike to reverse. With a shape: its time scale T, 8 ms to 6 s."],
             ["FREEZE + tap DISP", "Envelope: MRPH · PNCH · STAK · CLAP · BNCE · GHST · BLOM · GATE · BELL · HUMP · SWEL · STRS · VIBE · LOOP · RAND · GLTC"],
             ["FREEZE + tap SAVE", "AMOD mode: LAG · SPLT · WOBL · SLOW · FLUT · FOLD · STEP · INVR · BALL"],
             ["DISP + WET", "ASYM (AMOD amount)"],
             ["DISP + TUNE", "JITR"],
             ["RVB", "ENV DEPTH, unipolar, to the filter. The VCA always follows the envelope."],
         ], ("Control", "Function")) + '</div>')

h.append('<div class="layerpage"><h2>Buttons, menus, LEDs</h2>' +
         table([
             ["tap DISP / SAVE", "Voice select, FREEZE = OK."],
             ["hold DISP 1 s", "LOAD: DISP / SAVE step the 16 slots, FREEZE loads the slot's <b>voice and voice parameters</b>, instantly. Nothing else changes."],
             ["hold SAVE 1 s", "SAVE: the same, FREEZE writes the slot and the WET CV with it."],
             ["hold FREEZE + tap DISP / SAVE", "Envelope / AMOD mode."],
             ["DISP + SAVE 2 s", "Calibration: V/OCT at 1 V and 3 V; the CV jacks' zero (leave SIZE, TEXTURE and WET unpatched)."],
         ], ("Action", "Result")) +
         '<h4>LEDs</h4><p>While editing: 12 steps across 4 LEDs, each LED off → green → yellow → red before the next one starts. '
         'A slot recalled by the preset CV shows its number for half a second.</p>'
         '<h2>Preset CV on the WET jack</h2>' +
         table([
             ["Save", "SAVE stores the WET CV with the slot. Below about 0.2 V (nothing patched) the slot gets no CV. "
                      "A CV belongs to one slot: saving another slot at the same CV takes it over."],
             ["What a slot holds", "Only the voice and its 5 voice parameters. Cutoff, envelope, cloud and the rest stay as they are."],
             ["Recall", "When the CV holds still 2 ms, the slot with the nearest CV (within about ±0.12 V) loads. "
                        "A CV that stays put never reloads; it loads again after it leaves and comes back. "
                        "Nothing loads while the SAVE menu is open."],
             ["Morph", "The voice parameters glide in a straight line to the slot's values over a fixed 8 s. "
                       "A different voice switches at once and its parameters glide from where the knobs were. "
                       "A new recall mid-glide starts from where the sound is. LOAD from the menu is instant."],
             ["Moving a control", "Stops the glide for that parameter. The DENSITY fader picks up as after a LOAD."],
             ["Flash", "A CV recall does not write the flash (so a sequenced CV causes no dropouts); the sound returns on the next save."],
         ], ("", "")) +
         '<h2>Removed or fixed</h2>' +
         table([
             ["Filter type", "fixed LP24"],
             ["VCA depth", "fixed 1: always enveloped"],
             ["Input level / route", "fixed: into the filter at unity"],
             ["Transpose", "gone"],
             ["Cloud grain size, density, feedback, scatter", "fixed at 0.5, the settings in the renders. "
              "<b>Freezing the cloud is no longer reachable.</b> " + OPEN + " Do you want it back?"],
             ["Cloud grain jitter", "gone; JITR is the envelope's jitter"],
         ], ("What", "Now")) + '</div>')

head = open(os.path.join(HERE, "manual_head.html"), encoding="utf-8").read()
head = head.split("<body>")[0].replace("<title>Monsoon-LNX: user manual</title>", "<title>Monsoon-LNX status</title>\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<meta name=\"claude:search\" content=\"A status snapshot of a synth firmware for a Eurorack module: front-panel drawings for each control layer, with each function's status. Tables list the voice parameters, envelope modes, buttons, LEDs and the preset CV scheme. Reads like a short illustrated spec sheet or panel map.\">")
extra = """<style>
  .st { display:inline-block; padding:0 1.4mm; border-radius:1mm; font-size:7.4pt; font-weight:700; color:#fff; white-space:nowrap; }
  .st.b { background:#2e9e5b; } .st.p { background:#2f6fd6; } .st.o { background:#7b3fc4; }
  .two { gap: 10mm; margin-top: 4mm; } .two svg { width: 62mm !important; margin: 0 auto; }
  .layerpage h2 { margin-top: 0; }
  @media screen { body { max-width: 1100px; margin: 0 auto; padding: 16px; } .layerpage { margin-top: 10mm; }
    td:first-child { white-space: normal; } }
  @media screen and (max-width: 760px) { .layer, .two { grid-template-columns: minmax(0,1fr); } .layer .pnl { max-width: 360px; margin: 0 auto; }
    .two svg { width: 100% !important; } table { font-size: 13px; } }
  @media screen and (prefers-color-scheme: dark) { :root:not([data-theme=light]) body { background: #f7f8fa; } }
</style>"""
doc = head + extra + "<body>\n" + "\n".join(h) + "\n</body></html>\n"
out_dir = os.path.join(ROOT, "build", "manual")
os.makedirs(out_dir, exist_ok=True)
page = os.path.join(out_dir, "status.html")
open(page, "w", encoding="utf-8").write(doc)
pdf = os.path.join(ROOT, "docs", "Monsoon-LNX_status.pdf")
for b in (r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
          r"C:\Program Files\Microsoft\Edge\Application\msedge.exe"):
    if os.path.exists(b):
        subprocess.run([b, "--headless", "--disable-gpu", "--no-pdf-header-footer",
                        "--print-to-pdf=" + pdf, "file:///" + page.replace("\\", "/")], check=True, timeout=120)
        print("wrote", pdf)
        break
