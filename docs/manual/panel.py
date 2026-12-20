"""The Monsoon front panel as SVG, for the manual.

Geometry from the Monsoon panel key (jakplugg/Monsoon, panel_key.pdf), in
panel units of about 0.2 mm (the 12HP panel is 265 x 565). panel_svg() draws
the panel and writes a label on or under each control."""
import html

W, H = 265, 565

# name: (kind, x, y)
CONTROLS = {
    "DISP": ("button", 44, 56),
    "SAVE": ("button", 222, 56),
    "TUNE": ("knob", 48, 119),
    "IN LEVEL": ("knob", 48, 207),
    "POSITION": ("fader", 112, 0),
    "DENSITY": ("fader", 155, 0),
    "SIZE": ("fader", 199, 0),
    "TEXTURE": ("fader", 242, 0),
    "WET": ("small", 39, 318),
    "STER": ("small", 102, 318),
    "FBK": ("small", 163, 318),
    "RVB": ("small", 225, 318),
    "FREEZE": ("freeze", 117, 495),
}
LEDS = [(82, 56), (117, 56), (150, 56), (184, 56)]
FADER_TOP, FADER_BOTTOM = 90, 257
# jacks: name, x, y, printed label (None: the CV jack under a small knob)
JACKS = [
    ("WET CV", 39, 391, None), ("STER CV", 102, 391, None),
    ("FBK CV", 163, 391, None), ("RVB CV", 225, 391, None),
    ("V/OCT", 21, 439, "V/OCT"), ("TRIG", 64, 439, "TRIG"),
    ("POSITION CV", 109, 439, "POSITION"), ("DENSITY CV", 155, 439, "DENSITY"),
    ("SIZE CV", 199, 439, "SIZE"), ("TEXTURE CV", 244, 439, "TEXTURE"),
    ("IN L", 21, 495, "L"), ("IN R", 64, 495, "R"),
    ("FREEZE jack", 155, 495, "FREEZE"),
    ("OUT L", 199, 495, "L"), ("OUT R", 244, 495, "R"),
]

INK = "#1b1d22"
GREY = "#8a909c"
PANEL = "#f7f8fa"
LAYER_COLOURS = {"PLAY": "#1b1d22", "DISP": "#2e9e5b", "FREEZE": "#c99a12",
                 "VOICE": "#cf3b3b"}


def _e(s):
    return html.escape(s)


def _text(x, y, lines, size, fill, weight=400, anchor="middle", lh=1.15):
    out = []
    for i, line in enumerate(lines):
        out.append(f'<text x="{x}" y="{y + i * size * lh:.1f}" font-size="{size}" '
                   f'font-weight="{weight}" fill="{fill}" text-anchor="{anchor}">{_e(line)}</text>')
    return "".join(out)


def panel_svg(labels, colour=INK, held=(), tapped=(), jack_labels=None,
              crop=None, width="100%", button_notes=None, title=None):
    """labels: control name -> list of lines (the first is drawn bold).
    held / tapped: buttons drawn as held (filled in the colour) or tapped
    (ringed). jack_labels: jack name -> short text drawn under the jack.
    crop: (y0, y1) to show only part of the panel. button_notes: control
    name -> list of lines drawn next to a button."""
    y0, y1 = crop if crop else (0, H)
    s = []
    s.append(f'<svg viewBox="-6 {y0 - 6} {W + 12} {y1 - y0 + 12}" width="{width}" '
             f'xmlns="http://www.w3.org/2000/svg" style="display:block">')
    s.append(f'<rect x="0" y="0" width="{W}" height="{H}" rx="4" fill="{PANEL}" stroke="#b9bec8" stroke-width="1.2"/>')
    # rails and holes
    for hx, hy in ((33, 13), (233, 13), (33, 553), (233, 553)):
        s.append(f'<rect x="{hx - 11}" y="{hy - 5}" width="22" height="10" rx="5" fill="#fff" stroke="#9aa1ad"/>')
    s.append(_text(132, 16, ["M O N S O O N"], 9, "#9fb3c8", 600))
    s.append(_text(132, 557, ["Jak Plugg"], 8, "#9fb3c8"))
    if title:
        s.append(_text(132, 30, [title], 10, colour, 700))
    # LEDs
    for i, (lx, ly) in enumerate(LEDS):
        s.append(f'<circle cx="{lx}" cy="{ly}" r="5.5" fill="#fff" stroke="#6b7280" stroke-width="1"/>')
        s.append(_text(lx, ly + 17, [str(i + 1)], 7, GREY))
    # fader LEDs (hardware only)
    for fx in (112, 242):
        s.append(f'<circle cx="{fx}" cy="83" r="3" fill="#fff" stroke="#9aa1ad"/>')

    def lab(name):
        return labels.get(name)

    for name, (kind, x, y) in CONTROLS.items():
        lines = lab(name)
        active = lines is not None
        stroke = colour if active else "#9aa1ad"
        if kind == "knob":
            s.append(f'<circle cx="{x}" cy="{y}" r="20" fill="#fff" stroke="{stroke}" stroke-width="{2.4 if active else 1.4}"/>')
            s.append(f'<line x1="{x}" y1="{y}" x2="{x}" y2="{y - 15}" stroke="{stroke}" stroke-width="2"/>')
            s.append(_text(x, y + 30, [name], 7.5, GREY, 600))
            if lines:
                s.append(_text(x, y + 42, lines[:1], 9.5, colour, 700))
                s.append(_text(x, y + 53, lines[1:], 7.5, INK))
        elif kind == "small":
            s.append(f'<circle cx="{x}" cy="{y}" r="15" fill="#fff" stroke="{stroke}" stroke-width="{2.2 if active else 1.4}"/>')
            s.append(f'<line x1="{x}" y1="{y}" x2="{x}" y2="{y - 11}" stroke="{stroke}" stroke-width="1.8"/>')
            s.append(_text(x, y - 21, [name], 7.5, GREY, 600))
            if lines:
                s.append(_text(x, y + 27, lines[:1], 9, colour, 700))
                s.append(_text(x, y + 37, lines[1:], 7, INK))
        elif kind == "fader":
            s.append(f'<rect x="{x - 5}" y="{FADER_TOP}" width="10" height="{FADER_BOTTOM - FADER_TOP}" rx="3" '
                     f'fill="#e8eaef" stroke="{stroke}" stroke-width="{1.8 if active else 1}"/>')
            s.append(f'<rect x="{x - 12}" y="{(FADER_TOP + FADER_BOTTOM) / 2 - 5}" width="24" height="10" rx="2" fill="{stroke if active else "#9aa1ad"}"/>')
            s.append(_text(x, FADER_BOTTOM + 13, [name], 7, GREY, 600))
            if lines and len(lines[0]) <= 3:
                # a short tag (P2): upright under the fader
                s.append(_text(x, FADER_BOTTOM + 27, lines[:1], 11, colour, 700))
            elif lines:
                # the name runs up the fader slot, read from below
                s.append(f'<g transform="translate({x - 17},{FADER_BOTTOM - 4}) rotate(-90)">'
                         + _text(0, 0, lines[:1], 9.5, colour, 700, anchor="start")
                         + _text(0, 9, lines[1:2], 7, INK, anchor="start") + '</g>')
        elif kind == "button":
            hld = name in held
            tap = name in tapped
            fill = colour if hld else "#fff"
            s.append(f'<circle cx="{x}" cy="{y}" r="9" fill="{fill}" stroke="{colour if (hld or tap) else "#6b7280"}" stroke-width="1.6"/>')
            if tap:
                s.append(f'<circle cx="{x}" cy="{y}" r="14" fill="none" stroke="{colour}" stroke-width="1.4" stroke-dasharray="3 2"/>')
            s.append(_text(x, y - 15, [name], 7.5, GREY, 600))
            if lines:
                s.append(_text(x, y + 24, lines[:1], 8, colour, 700))
                s.append(_text(x, y + 33, lines[1:], 7, INK))
        elif kind == "freeze":
            hld = name in held
            tap = name in tapped
            s.append(f'<circle cx="{x}" cy="{y}" r="18" fill="{colour if hld else "#fff"}" '
                     f'stroke="{colour if (hld or tap) else "#6b7280"}" stroke-width="1.8"/>')
            if tap:
                s.append(f'<circle cx="{x}" cy="{y}" r="23" fill="none" stroke="{colour}" stroke-width="1.4" stroke-dasharray="3 2"/>')
            s.append(_text(x + 19, y + 31, ["FREEZE"], 7, GREY, 600))
            if lines:
                s.append(_text(x, y + 43, lines[:1], 8, colour, 700))
                s.append(_text(x, y + 52, lines[1:], 7, INK))

    # jacks
    for name, x, y, printed in JACKS:
        jl = (jack_labels or {}).get(name)
        s.append(f'<circle cx="{x}" cy="{y}" r="13" fill="#fff" stroke="{INK if jl else "#6b7280"}" stroke-width="{2.6 if jl else 2}"/>')
        s.append(f'<circle cx="{x}" cy="{y}" r="5" fill="#2b2f36"/>')
        if printed and name != "FREEZE jack":
            s.append(_text(x, y + 22, [printed], 6.5, GREY, 600))
        if jl:
            s.append(_text(x, y - 16, [jl], 7, "#2f6fd6", 700))
    s.append(_text(42, 517 + 12, ["IN"], 6.5, GREY, 600))
    s.append(_text(221, 517 + 12, ["OUT"], 6.5, GREY, 600))
    for name, lines in (button_notes or {}).items():
        kind, x, y = CONTROLS[name]
        s.append(_text(x, y, lines, 7.5, colour, 600))
    s.append('</svg>')
    return "".join(s)
