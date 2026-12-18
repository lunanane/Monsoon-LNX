#!/usr/bin/env python3
"""Builds build/listen/index.html: a listening page for the cloud renders.

Reads the scenarios from test/cloud/render_cloud.cc, the measurements from
build/cloud/report.txt (the harness output) and the MOOD anchors from
monsoon/dsp/cloud.h, so the page always matches the code. The MP3s are
expected in build/listen/audio/ (ffmpeg from build/cloud/*.wav).
"""
import html
import json
import math
import re

ROOT = "."
cc = open(f"{ROOT}/test/cloud/render_cloud.cc", encoding="utf-8").read()
report = open(f"{ROOT}/build/cloud/report.txt", encoding="utf-8").read()
cloud = open(f"{ROOT}/monsoon/dsp/cloud.h", encoding="utf-8").read()

MOODS = ["Dark", "Melancholic", "Warm", "Wash", "Airy", "Euphoric", "Sparkling", "Chaotic"]
MOOD_TEXT = [
    "Long low grains, the octave below, slow heavy drift. Ominous.",
    "A minor third creeps in; slower, wistful.",
    "Tape-like wow in the detune, close to the note. Nostalgic.",
    "The wide-open scatter: long grains all over the buffer, fifths and octaves, a big hall.",
    "Lighter grains, a major third and octaves above. Hopeful.",
    "Octaves fed back up into shimmer. Bright and blooming.",
    "Short bright grains, restless, some reversed.",
    "Tiny grains anywhere, any interval, half of them backwards.",
]
INTERVALS = ["−24", "−12", "−5", "0", "+3", "+4", "+7", "+12", "+19", "+24"]

# Anchors: 14 numbers + level, then the odds.
anchors = []
for m in re.finditer(r"\{\s*([\d.f,\s]+?)\{([\d,\s]+)\}\s*\}", cloud):
    nums = [float(x.rstrip("f")) for x in m.group(1).replace("\n", " ").split(",") if x.strip()]
    odds = [int(x) for x in m.group(2).split(",")]
    if len(nums) == 15 and len(odds) == 10:
        anchors.append({
            "size": nums[0], "density": nums[1], "spray": nums[3], "reverse": nums[4],
            "feedback": nums[6], "tail": nums[7], "lp": nums[9], "odds": odds,
        })
assert len(anchors) == 8, len(anchors)

PAT = re.compile(
    r'\{\s*"(\w+)",\s*"([^"]+)",\s*(\d+),\s*(\w+),\s*([\d.]+)f,\s*([\d./f]+?),\s*(-?[\d.]+f?),'
    r'\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f,\s*(-?[\d.]+)f?,\s*(\d+)\s*\}')


def num(s):
    s = s.rstrip("f")
    if "/" in s:
        a, b = s.split("/")
        return float(a.rstrip("f")) / float(b.rstrip("f").rstrip("."))
    return float(s)


VOICES = ["Plinky", "Moog", "Acid", "Unison", "Trio", "Phase", "Supersaw", "Strings", "Give", "Lofi"]
metrics = {}
for line in report.splitlines():
    p = line.split()
    if len(p) >= 8 and p[0] != "scenario" and p[1][0].isdigit():
        metrics[p[0]] = {"wet": float(p[1]), "corr": float(p[4]), "grains": float(p[6])}

clips = []
for m in PAT.finditer(cc):
    name, title, voice, pattern = m.group(1), m.group(2), int(m.group(3)), m.group(4)
    send, mood, mood_end = num(m.group(5)), num(m.group(6)), num(m.group(7))
    size, dens, fb, scat = (num(m.group(i)) for i in range(8, 12))
    freeze = num(m.group(12))
    me = metrics.get(name, {})
    clips.append({
        "name": name, "title": title, "voice": VOICES[voice], "pattern": pattern.lower(),
        "send": send, "mood": mood, "moodEnd": mood_end, "size": size, "density": dens,
        "feedback": fb, "scatter": scat, "freeze": freeze, "seconds": int(m.group(13)),
        "wetDb": round(20 * math.log10(me["wet"]), 1) if me else None,
        "corr": me.get("corr"), "grains": me.get("grains"),
    })
assert len(clips) >= 30, len(clips)

data = json.dumps({"clips": clips, "anchors": anchors, "moods": MOODS,
                   "moodText": MOOD_TEXT, "intervals": INTERVALS}, ensure_ascii=False)
# Keep it inert inside the script tag.
data = data.replace("</", "<\\/")

page = open(f"{ROOT}/tools/listen_template.html", encoding="utf-8").read()
page = page.replace("/*DATA*/null", data)
open(f"{ROOT}/build/listen/index.html", "w", encoding="utf-8").write(page)
print("wrote build/listen/index.html with", len(clips), "clips")
