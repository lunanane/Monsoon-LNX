"""Writes docs/manual/panels.html: chapter 2 of the manual, the panel drawn
once per layer with every control's job printed on it. Mirrors
monsoon/ui.cc (kLayerMap) and monsoon/patch.h; edit both."""
import os

from panel import panel_svg, LAYER_COLOURS

G, Y, R, K = (LAYER_COLOURS[k] for k in ("DISP", "FREEZE", "VOICE", "PLAY"))

PLAY = {
    "TUNE": ["CUTOFF", "filter, key-tracked"],
    "IN LEVEL": ["RESONANCE", "(hardware mod)"],
    "POSITION": ["ATTACK"],
    "DENSITY": ["DECAY"],
    "SIZE": ["CLOUD SEND"],
    "TEXTURE": ["MOOD", "cloud character"],
    "WET": ["SUB", "−1 −2 −3 oct"],
    "STER": ["NOISE", "level, colour"],
    "FBK": ["GLIDE"],
    "RVB": ["ENV DEPTH", "± filter env"],
    "DISP": ["voice −"],
    "SAVE": ["voice +"],
    "FREEZE": ["tap: trigger", "OK in menus"],
}
PLAY_JACKS = {
    "V/OCT": "pitch", "TRIG": "trig+gate", "FREEZE jack": "HOLD",
    "WET CV": "reso", "STER CV": "noise", "FBK CV": "glide", "RVB CV": "env",
    "POSITION CV": "attack", "DENSITY CV": "decay", "SIZE CV": "send", "TEXTURE CV": "mood",
    "IN L": "in", "IN R": "in", "OUT L": "out", "OUT R": "out",
}
DISP = {
    "TUNE": ["JITTER", "cloud: clock ↔ rain"],
    "POSITION": ["ATTACK CURVE", "log · lin · exp"],
    "DENSITY": ["DECAY CURVE"],
    "SIZE": ["PUNCH"],
    "TEXTURE": ["AMOD AMOUNT", "0 = plain envelope"],
    "WET": ["TIMBRE", "voice"],
    "STER": ["COLOR", "voice"],
    "FBK": ["WIDTH", "stereo 0–200 %"],
    "RVB": ["DRIVE", "into the filter"],
}
FREEZE = {
    "TUNE": ["TRANSPOSE", "±24 st (or resonance)"],
    "POSITION": ["GRAIN SIZE", "¼× · MOOD · 4×"],
    "DENSITY": ["GRAIN DENSITY", "¼× · MOOD · 4×"],
    "SIZE": ["FEEDBACK", "top = FREEZE the cloud"],
    "TEXTURE": ["SCATTER", "spray, width, jitter"],
    "WET": ["FILTER TYPE", "LP24 LP12 BP HP LPG"],
    "STER": ["VCA DEPTH", "0 = drone"],
    "FBK": ["INPUT LEVEL"],
    "RVB": ["INPUT ROUTE", "filter ↔ post-VCA"],
    "DISP": ["tap: ENV +"],
    "SAVE": ["tap: AMOD +"],
}
VOICE = {
    "TUNE": ["P1"], "POSITION": ["P2"], "DENSITY": ["P3"], "SIZE": ["P4"],
    "TEXTURE": ["P5"], "WET": ["TIMBRE"], "STER": ["COLOR"], "FBK": ["P6"], "RVB": ["P7"],
}

ROWS_PLAY = [
    ("TUNE", "<b>Cutoff</b>, 20 Hz–16 kHz; follows the keyboard by half"),
    ("IN LEVEL", "<b>Resonance</b> (hardware mod; without it: FREEZE + TUNE)"),
    ("POSITION", "<b>Attack</b>"),
    ("DENSITY", "<b>Decay</b> (with a shape envelope: its time scale)"),
    ("SIZE", "<b>Cloud send</b>: how much of the voice goes into the cloud"),
    ("TEXTURE", "<b>MOOD</b>: the cloud's character, dark → chaotic (ch. 6)"),
    ("WET", "<b>SUB</b>: −1, −2, −3 octaves (ch. 4)"),
    ("STER", "<b>NOISE</b>: level, then colour (ch. 5)"),
    ("FBK", "<b>Glide</b> time"),
    ("RVB", "<b>ENV DEPTH</b>: centre 0, right opens, left = anti-envelope (ch. 3)"),
    ("tap DISP / SAVE", "voice select −/+, then tap FREEZE = OK"),
    ("tap FREEZE", "manual trigger"),
]
ROWS_JACKS = [
    ("V/OCT", "pitch, snapped to semitones, 0 V = C3"),
    ("TRIG", "starts the envelope; its level is also the voice's gate"),
    ("FREEZE jack", "HOLD: while high the envelope waits at the end of the attack"),
    ("WET jack", "resonance CV (normalled to IN LEVEL with the mod)"),
    ("other CV jacks", "added to their fader / knob's PLAY function"),
    ("IN L / R", "into the filter (level and route: FREEZE layer)"),
]
ROWS_DISP = [
    ("TUNE", "<b>Jitter</b> of the cloud's grain starts. Centre = as MOOD says; left → a steady clock (rhythmic, can buzz), right → fully random (rain)"),
    ("POSITION", "attack curve: log ↔ linear ↔ exp"),
    ("DENSITY", "decay curve"),
    ("SIZE", "punch: a transient boost at the attack"),
    ("TEXTURE", "<b>AMOD amount</b>: how strongly the AMOD mode acts (0 = plain). The mode itself: hold FREEZE, tap SAVE (ch. 3)"),
    ("WET / STER", "voice TIMBRE / COLOR (the same two as in the VOICE layer)"),
    ("FBK", "stereo width, mid/side, 0–200 %"),
    ("RVB", "drive into the filter"),
]
ROWS_FREEZE = [
    ("TUNE", "transpose ±24 semitones (resonance instead on an unmodded unit)"),
    ("POSITION", "cloud grain size, ¼× to 4× MOOD's"),
    ("DENSITY", "cloud grain density, ¼× to 4× MOOD's"),
    ("SIZE", "cloud feedback; <b>at the top the cloud freezes</b> (LED 3 red)"),
    ("TEXTURE", "cloud scatter: spray, width and jitter together"),
    ("WET", "filter type: LP24 ladder, LP12, BP, HP, LPG"),
    ("STER", "envelope → VCA depth (0 = drone, the VCA stays open)"),
    ("FBK", "input level (IN L / R)"),
    ("RVB", "input route: into the filter ↔ after the VCA"),
    ("+ tap DISP", "<b>next envelope</b> (AD + 15 shapes, wraps around)"),
    ("+ tap SAVE", "<b>next AMOD mode</b> (9 modes, wraps around)"),
]
ROWS_VOICE = [
    ("WET", "<b>TIMBRE</b> of the selected voice"),
    ("STER", "<b>COLOR</b> of the selected voice"),
    ("TUNE", "<b>P1</b>"),
    ("POSITION", "<b>P2</b>"),
    ("DENSITY", "<b>P3</b>"),
    ("SIZE", "<b>P4</b>"),
    ("TEXTURE", "<b>P5</b>"),
    ("FBK", "<b>P6</b>"),
    ("RVB", "<b>P7</b>"),
]


def table(rows, head=("Control", "Function")):
    t = [f'<table><tr><th>{head[0]}</th><th>{head[1]}</th></tr>']
    for a, b in rows:
        t.append(f'<tr><td>{a}</td><td>{b}</td></tr>')
    t.append('</table>')
    return "".join(t)


def page(title, tag, intro, svg, side, first=False):
    return (f'<div class="layerpage{" first" if first else ""}"><h3>{tag} {title}</h3><p>{intro}</p>'
            f'<div class="layer"><div class="pnl">{svg}</div><div class="side">{side}</div></div></div>')


out = ['<h2 class="page">2. The panel, layer by layer</h2>']
out.append('<p>The same panel four times: once per layer. Each control shows its printed name in grey and its job in that '
           'layer in colour. Controls drawn grey do nothing new in that layer. IN LEVEL is resonance in every layer.</p>')
out.append(page("no button held", '<span class="tag tb">PLAY</span>',
                'The panel as you play it. The blue words above the jacks say what each jack does.',
                panel_svg(PLAY, K, jack_labels=PLAY_JACKS, title="PLAY"),
                table(ROWS_PLAY) + '<h4>Jacks</h4>' + table(ROWS_JACKS, ("Jack", "Function")), first=True))
out.append(page("hold DISP and move a control", '<span class="tag tg">DISP</span>',
                'The envelope\'s character, the cloud\'s jitter, and the voice\'s TIMBRE and COLOR. The LED bar shows the value in green.',
                panel_svg(DISP, G, held=("DISP",), title="hold DISP"),
                table(ROWS_DISP)))
out.append(page("hold FREEZE and move a control (or tap a button)", '<span class="tag ty">FREEZE</span>',
                'The filter, the cloud\'s fine controls and the inputs. The LED bar shows the value in yellow. '
                'While FREEZE is held, the two top buttons pick the envelope and the AMOD mode.',
                panel_svg(FREEZE, Y, held=("FREEZE",), tapped=("DISP", "SAVE"), title="hold FREEZE"),
                table(ROWS_FREEZE)))
out.append(page("hold SAVE and move a control", '<span class="tag tr">VOICE</span>',
                'The selected voice\'s own parameters: TIMBRE, COLOR and P1 to P7. Their meaning changes with the voice: '
                'every voice has its table in chapter 7. The LED bar shows the value in red.',
                panel_svg(VOICE, R, held=("SAVE",), title="hold SAVE"),
                table(ROWS_VOICE, ("Control", "Parameter")) +
                '<p class="small">Selecting a <i>different</i> voice loads that voice\'s stock P1–P7, so each voice starts from its '
                'designed sound. A preset keeps whatever you set. Hold SAVE for a full second without moving anything and '
                'you get the SAVE menu instead.</p>'))

HERE = os.path.dirname(os.path.abspath(__file__))
path = os.path.join(HERE, "panels.html")
open(path, "w", encoding="utf-8").write("\n".join(out) + "\n")
print("wrote", path)

# Chapter 8: buttons, menus and LEDs.
ENVELOPES = ["AD", "PUNCH", "STACK", "CLAP", "BOUNCE", "GHOST", "BLOOM", "GATE",
             "BELL", "HUMP", "SWELL", "STAIRS", "VIBE", "LOOP", "RANDOM", "GLITCH"]
AMODS = ["LAG", "SPLT", "WOBL", "SLOW", "FLUT", "FOLD", "STEP", "INVR", "BALL"]


def leds(i):
    c = ["g", "y", "r", "rg"][(i >> 2) & 3]
    return '<span class="ledrow">' + "".join(
        f'<i class="led{" " + c if k == (i & 3) else ""}"></i>' for k in range(4)) + '</span>'


def led_table(names):
    rows = (len(names) + 1) // 2
    t = ['<table><tr><th>#</th><th>LEDs</th><th>Name</th><th>#</th><th>LEDs</th><th>Name</th></tr>']
    for r in range(rows):
        cells = []
        for i in (r, r + rows):
            if i < len(names):
                cells.append(f'<td>{i + 1}</td><td>{leds(i)}</td><td>{names[i]}</td>')
            else:
                cells.append('<td></td><td></td><td></td>')
        t.append('<tr>' + "".join(cells) + '</tr>')
    t.append('</table>')
    return "".join(t)


combo_env = panel_svg({"DISP": ["tap"], "FREEZE": ["hold"]}, Y, held=("FREEZE",), tapped=("DISP",),
                      title="next envelope")
combo_amod = panel_svg({"SAVE": ["tap"], "FREEZE": ["hold"]}, Y, held=("FREEZE",), tapped=("SAVE",),
                       title="next AMOD mode")
b = ['<h2 class="page">8. Buttons, menus and LEDs</h2>']
b.append('<table><tr><th>Action</th><th>Result</th></tr>'
         '<tr><td>Tap DISP / SAVE</td><td><b>Voice select</b>: previous / next voice. The LEDs show the candidate (the sound does not change yet). <b>Tap FREEZE = OK.</b> A <i>different</i> voice starts from its own stock P1–P7; TIMBRE and COLOR stay where they are. Leaves after 8 s without a tap.</td></tr>'
         '<tr><td>Hold FREEZE + tap DISP</td><td><b>Next envelope</b>: AD and 15 shapes, wrapping around. Heard at once; releasing FREEZE stores it.</td></tr>'
         '<tr><td>Hold FREEZE + tap SAVE</td><td><b>Next AMOD mode</b> (9, wrapping around). Heard at once; the FREEZE LED blinks while the LEDs show it. The amount is DISP + TEXTURE.</td></tr>'
         '<tr><td>Hold FREEZE 0.6 s</td><td>shows the current envelope (nothing changes)</td></tr>'
         '<tr><td>Hold DISP 1 s</td><td><b>LOAD</b>: DISP / SAVE step through the 16 slots (used slots blink slowly, empty ones flicker), FREEZE loads. Hold DISP again to leave.</td></tr>'
         '<tr><td>Hold SAVE 1 s</td><td><b>SAVE</b>: the same, the LEDs blink fast, FREEZE writes (red flash). Hold SAVE again to leave. <i>Move a control within the first second to get the VOICE layer instead.</i></td></tr>'
         '<tr><td>Tap FREEZE</td><td>a manual trigger (with a 10 ms gate)</td></tr>'
         '<tr><td>Hold DISP + SAVE 2 s</td><td>calibration (chapter 9)</td></tr></table>')
b.append('<p>A preset holds everything: all four layers, the voice, the envelope and the AMOD mode. The current sound is saved by itself about a second after any change.</p>')
b.append('<h3>Reading an index on the LEDs</h3><p>Voices, slots, envelopes and AMOD modes are shown the same way: <b>which LED</b> is the position in a group of four, <b>its colour</b> is the group (green 1–4, yellow 5–8, red 9–12, red/green alternating 13–16). Voices 17–32 show the same pattern <b>blinking slowly</b>. The list of voices with their LEDs is in chapter 7.</p>')
b.append('<table><tr><th>Situation</th><th>LEDs</th></tr>'
         '<tr><td>PLAY</td><td>LED 1 amp envelope, LED 2 filter envelope, LED 3 cloud return (red while frozen), LED 4 output (red = limiter working)</td></tr>'
         '<tr><td>Editing a layer</td><td>a bar of the value being changed: green DISP, yellow FREEZE, red VOICE</td></tr>'
         '<tr><td>Voice / slot / envelope / AMOD</td><td>the index (above)</td></tr>'
         '<tr><td>Confirmation</td><td>all green (load, voice, envelope, AMOD) or red (save)</td></tr>'
         '<tr><td>FREEZE LED</td><td>follows the amp envelope; steady while an envelope is shown, blinking fast for AMOD and in SAVE</td></tr></table>')
b.append('<h3 class="page">Envelope and AMOD select</h3>'
         '<p>Hold FREEZE (yellow in the drawings) and tap one of the two top buttons. Each tap steps forward and wraps around: after GLITCH comes AD, after BALL comes LAG. '
         'You hear the change at once and the LEDs show where you are; releasing FREEZE stores it. Release FREEZE before you move a control, or that control edits the FREEZE layer.</p>')
b.append('<div class="combos">'
         '<div><div class="pnl">' + combo_env + '</div><p class="cap"><b>Hold FREEZE, tap DISP</b>: next envelope.</p>'
         '<h4>Envelopes</h4>' + led_table(ENVELOPES) + '</div>'
         '<div><div class="pnl">' + combo_amod + '</div><p class="cap"><b>Hold FREEZE, tap SAVE</b>: next AMOD mode (its amount: DISP + TEXTURE).</p>'
         '<h4>AMOD modes</h4>' + led_table(AMODS) + '</div></div>')
path = os.path.join(HERE, "buttons.html")
open(path, "w", encoding="utf-8").write("\n".join(b) + "\n")
print("wrote", path)
