#!/usr/bin/env python3
"""Build the sound board page (docs/sound-board.md) as one self-contained HTML file.

    sound_board_page.py --board DIR --mac DIR --speech DIR --out FILE.html

DIR for --board holds one folder per set of renders, each with adlib/, roland/ and speaker/ (the output of
sound_board_render.py, with its index.json): std/ (every id once), good/ and nice/ (43, each of its two calls), long/ (music to the end), held/ (asked for again
every step), eng/ (the engine at set speeds, labels 1000 + knots, rendered with --fix D104) and engorig/ (the same
without the fix, PC speaker only). --mac holds the decoded Mac WAVs (NNN_name.wav), --speech the nine words cut from
SPEECH.117. Every clip is encoded to mono MP3 with ffmpeg and embedded as base64, so the page needs no other file. The
audio never goes in the repository: only this script and tools/sound_board_template.html do.

Which Mac recording stands beside which DOS sound is the result of docs/sound-code-proof.md; change it there first.
"""
import argparse
import base64
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))

MAC_NAMES = {
    200: "Title music", 304: "Large explosion", 305: "Small explosion", 306: "Cannon", 307: "Blue warning",
    308: "Yellow warning", 309: "Red warning", 310: "Tire screech", 311: "Engine spool up", 312: "Engine spool down",
    313: "Missile", 314: "Stall horn", 315: "Drop chaff", 316: "Drop bomb", 317: "Catapult", 318: "Camera",
    319: "Landing gear", 320: "Eject", 321: "Death music", 322: "Good mission", 323: "Bay door", 324: "Hangar door",
    325: "Impact", 500: "Jet sound (the engine loop)",
}
MAC_USE = {
    200: "The tune of DOS 38, so the game plays it there. The Mac itself plays it over its opening, its credits, and the launch screen and movie.",
    304: "Same as DOS 4, your own aircraft being hit included.", 305: "Same as DOS 5.", 306: "Same as DOS 6.",
    307: "Same as DOS 7, and a refused weapon release (DOS 32). The Mac also plays it when the countermeasures run out, where DOS is silent.",
    308: "Same as DOS 8.", 309: "Same as DOS 9.", 310: "Same as DOS 10.",
    311: "Same as DOS 11. The Mac also starts its engine with it (DOS 24), then loops 500.",
    312: "Same as DOS 12. The Mac also stops its engine with it (DOS 25).",
    313: "Same as DOS 13.", 314: "Same as DOS 14.", 315: "Same as DOS 15.", 316: "Same as DOS 16.", 317: "Same as DOS 17.",
    318: "Same as DOS 18.", 319: "Same as DOS 19.", 320: "Same as DOS 20.",
    321: "Killed: the cemetery picture (DOS 37).",
    322: "Awards (DOS 36). The Mac plays it again for the rescue and captured pictures; the game plays 200 there, by your ear.",
    323: "Checked: the Mac has two separate requests for it, the bay-door key in flight and choosing a bay on the weapons page. DOS uses two sounds (31 and 29) for those, the Mac one. The game also plays it for the launch animation.",
    324: "Checked: requested in one place only, the wipe that opens the first picture of a flight. DOS draws no wipe and asks for nothing there, so the game does not play it.",
    325: "Checked: placing a weapon on the weapons page (DOS 30). The Mac also plays it with the red flash when you are hit (the game keeps the explosion there), when its pause window opens and closes, and for the Approved stamp.",
    500: "Checked twice: loops between spool up and spool down at one fixed pitch. The Mac program opens the sound, plays it, waits and repeats; it has no command that changes rate, pitch or volume, and never hands the airspeed to its sound code.",
}
# Rows: (key, title, the moment, DOS clip, Mac recordings). The DOS clip is an id, "@N" (the engine at N knots), or None.
# A Mac recording is a resource number, or a tuple of word numbers for a radio call.
REVIEWED = [
    ("dos-38", "Sound 38: rescued or captured picture", "Changed to 200, the same tune, as you said. (The Mac plays 322 at this moment.)", 38, [200, 322]),
    ("hit", "Sound 4: your aircraft is hit", "Changed back to 304, the explosion. (The Mac plays 325 with its red flash.)", 4, [304, 325]),
    ("dos-31", "Sound 31 in the menus: launch animation", "You were right to doubt it. The Mac movie holds only pictures, but its title music (200) plays over it. DOS uses its bay-door sound here, so the game now plays 323, the Mac's bay door. It lasts about as long as the animation.", 31, [323, 324, 200]),
]
GROUPS = [
    ("Music", "", [
        ("dos-3", "Sound 3: intro music", "The opening. No Mac recording has this tune: the Mac plays its title music (200) over its own opening.", 3, []),
        ("dos-36", "Sound 36: awards music", "The Mac repeats it until you leave the page, so the game does too.", 36, [322]),
        ("dos-37", "Sound 37: killed, the cemetery picture", "", 37, [321]),
        ("dos-39", "Sound 39: landed picture", "Checked: the Mac has three endings with music and none for a normal landing. The PC speaker driver has an empty entry for it.", 39, []),
    ]),
    ("Flight effects", "The Mac uses the DOS number plus 300 for all of these, at the same moments.", [
        ("dos-4", "Sound 4: large explosion", "Crashes, hard landings and large hits.", 4, [304]),
        ("dos-5", "Sound 5: small explosion", "Smaller hits. Ejecting plays this and Sound 20 together.", 5, [305]),
        ("dos-6", "Sound 6: cannon", "", 6, [306]),
        ("dos-7", "Sound 7: blue warning", "", 7, [307]),
        ("dos-8", "Sound 8: yellow warning", "", 8, [308]),
        ("dos-9", "Sound 9: red warning", "A missile is close.", 9, [309]),
        ("dos-10", "Sound 10: tires touch the runway", "", 10, [310]),
        ("dos-11", "Sound 11: engine spools up", "The moment the throttle leaves zero. Plays once.", 11, [311]),
        ("dos-12", "Sound 12: engine spools down", "The moment the throttle is cut. Plays once.", 12, [312]),
        ("dos-13", "Sound 13: missile released", "", 13, [313]),
        ("dos-14", "Sound 14: stall horn", "", 14, [314]),
        ("dos-15", "Sound 15: countermeasure released", "", 15, [315]),
        ("dos-16", "Sound 16: bomb released", "", 16, [316]),
        ("dos-17", "Sound 17: carrier catapult", "", 17, [317]),
        ("dos-18", "Sound 18: camera", "", 18, [318]),
        ("dos-19", "Sound 19: landing gear", "", 19, [319]),
        ("dos-20", "Sound 20: ejection", "Both games ask for two sounds at once here: the small explosion (5) and this.", 20, [320]),
        ("dos-32", "Sound 32: weapon release refused", "For example, on the ground. The Mac plays its blue warning at the same refusal.", 32, [307]),
        ("bay", "Sound 31 in flight: bay doors", "", 31, [323]),
    ]),
    ("Engine", "DOS changes the engine note with the airspeed. The Mac does not, so the game keeps the DOS engine. "
               "The PC speaker driver never passed the speed on and whistled at one pitch; that is now fixed. "
               "In the PC speaker column, the second button is the original, unfixed sound.", [
        ("engine-0", "Standing still", "Every driver should be silent here.", "@0", []),
        ("engine-150", "150 knots", "", "@150", [500]),
        ("engine-300", "300 knots", "", "@300", [500]),
        ("engine-500", "500 knots", "", "@500", [500]),
        ("engine-700", "700 knots", "The highest speed the PC speaker driver can follow.", "@700", [500]),
        ("dos-24", "Sound 24: engine on", "Sound 11 is the one-time spool up; this is the steady note after it, switched on while the throttle is open. The Mac has no separate sound for it: it plays 311 again and loops 500.", "@300", [311, 500]),
        ("dos-25", "Sound 25: engine off", "Sound 12 is the one-time spool down; this only switches the steady note off. The Mac uses 312 for both.", None, [312]),
    ]),
    ("Menus, briefing and weapons page", "", [
        ("dos-26", "Sound 26: waiting for a click", "DOS only.", 26, []),
        ("dos-27", "Sound 27: highlight moves to another option", "The Mac asks for this sound but has no recording of it, so it is silent there.", 27, []),
        ("dos-28", "Sound 28: marks drawn on the map", "Briefing map and debrief route. The Mac asks for this one too, with no recording.", 28, []),
        ("dos-29", "Sound 29: a bay is chosen", "Checked: both games ask for it when you pick one of the four bays. DOS also clicks if that bay is already selected; the Mac does not.", 29, [323]),
        ("dos-30", "Sound 30: a weapon is placed", "Checked: both games ask for it as the weapon goes into the selected bay.", 30, [325]),
        ("dos-33", "Sound 33: typing a pilot's name", "Checked: the Mac never asks for a sound here; its whole program has 38 direct sound requests and none is for typing.", 33, []),
        ("dos-34", "Sound 34: choice refused", "Checked: the bay holds the Special Equipment your mission needs. The Mac has no refusal here: clicking a weapon that is already loaded empties the bay instead.", 34, []),
        ("dos-35", "Sound 35: cancel", "Checked: the Mac never asks for a sound here.", 35, []),
    ]),
    ("Radio calls", "The Mac calls are its separate words played one after another, as the game does it. The AdLib pitch you heard is real: its driver plays the speech file about 5% faster than the PC speaker's (7,955 against 7,550 samples a second), and the Mac recordings run at 7,418. Roland has no voice of its own, so its driver uses the PC speaker.", [
        ("dos-41", "Sound 41: Primary target hit", "", 41, [(0, 1, 2)]),
        ("dos-42", "Sound 42: Target hit", "", 42, [(1, 2)]),
        ("dos-43", "Sound 43: Good landing, or Nice landing", "Every version has both, picked by chance each time. The old clips caught only one each; both are here now.", 43, [(3, 5), (4, 5)]),
        ("dos-44", "Sound 44: Cleared for take off", "", 44, [(6, 7)]),
        ("dos-45", "Sound 45: Cleared to land", "", 45, [(6, 8)]),
    ]),
]
SPEECH = ["primary", "target", "hit", "good", "nice", "landing", "cleared", "for take off", "to land"]
HELD = {7, 8, 9, 11, 12, 14}               # the game asks for these again while they last
MUSIC = {3, 36, 37, 38, 39}
KINDS = ("adlib", "roland", "speaker")


def seconds(path):
    with wave.open(path) as w:
        return w.getnframes() / w.getframerate()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--board", required=True)
    ap.add_argument("--mac", required=True)
    ap.add_argument("--speech", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    if not shutil.which("ffmpeg"):
        raise SystemExit("ffmpeg is needed to encode the clips")
    tmp = tempfile.mkdtemp()
    clips = {}

    def add(key, path, secs, capped=False):
        if key not in clips:
            if not path.endswith(".mp3"):
                out = os.path.join(tmp, "c.mp3")
                if subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", path, "-ac", "1", "-ar", "22050", "-b:a", "48k", out]).returncode:
                    raise SystemExit("ffmpeg failed on " + path)
                path = out
            with open(path, "rb") as f:
                clips[key] = {"b": base64.b64encode(f.read()).decode(), "s": round(secs, 2), "c": capped}
        return key

    sets = {}                                  # (set, kind) -> {id: entry}
    for s in ("std", "long", "held", "eng", "engorig", "good", "nice"):
        for kind in KINDS:
            idx = os.path.join(a.board, s, kind, "index.json")
            sets[s, kind] = {e["id"]: e for e in json.load(open(idx))} if os.path.exists(idx) else {}

    def render(s, kind, i):
        e = sets[s, kind].get(i)
        return e and add("%s-%s-%d" % (s, kind, i), os.path.join(a.board, s, kind, e["file"]), e["seconds"], bool(e.get("capped")))

    mac_file = {}
    for f in glob.glob(os.path.join(a.mac, "*.wav")):
        m = re.match(r"(\d+)_", os.path.basename(f))
        if m:
            mac_file[int(m.group(1))] = f
    missing = [r for r in list(MAC_NAMES) + list(range(1000, 1009)) if r not in mac_file]
    unknown = [r for r in mac_file if r not in MAC_NAMES and not 1000 <= r <= 1008]
    if missing or unknown:
        raise SystemExit("Mac recordings missing %s, not described %s" % (missing, unknown))

    def mac(res):
        if isinstance(res, int):
            return [add("mac-%d" % res, mac_file[res], seconds(mac_file[res])), str(res)]
        out = os.path.join(tmp, "w.wav")       # a radio call: its words, one after another
        with wave.open(out, "wb") as w:
            for k, n in enumerate(res):
                with wave.open(mac_file[1000 + n]) as r:
                    if k == 0:
                        w.setparams(r.getparams())
                    w.writeframes(r.readframes(r.getnframes()))
        return [add("macw-" + "-".join(map(str, res)), out, seconds(out)), SPEECH[res[0]]]

    def make(row):
        key, title, sub, dos, macs = row
        cells = {}
        for kind in KINDS:
            buttons = []
            if isinstance(dos, str):
                label = 1000 + int(dos[1:])
                for s, text in (("eng", ""), ("engorig", "original")):
                    c = render(s, kind, label)
                    if c:
                        buttons.append([c, text])
            elif dos == 43:                       # two calls picked by a tick counter: good landing, nice landing
                buttons = [[render(s, kind, dos), s] for s in ("good", "nice") if sets[s, kind].get(dos)]
            elif dos is not None:
                c = render("long", kind, dos) or render("std", kind, dos)
                if c:
                    buttons.append([c, ""])
                    h = sets["held", kind].get(dos)   # offered only when it lasts meaningfully longer than one request
                    if dos in HELD and h and h["seconds"] >= clips[c]["s"] + 0.4:
                        buttons.append([render("held", kind, dos), "held"])
            if buttons:
                cells[kind] = buttons
        if macs:
            cells["mac"] = [mac(r) for r in macs]
            if len(macs) == 1 and not isinstance(macs[0], int):
                cells["mac"][0][1] = ""
        if key.startswith("engine") or key == "dos-24":
            plays = "DOS engine"
        elif key == "dos-25":
            plays = "Silence"
        elif macs:
            plays = "Mac" + (" %d" % macs[0] if isinstance(macs[0], int) else "")
        else:
            plays = next(n for k, n in (("roland", "Roland"), ("adlib", "AdLib"), ("speaker", "PC speaker")) if k in cells and (dos in MUSIC or k != "roland"))
        return {"key": key, "title": title, "sub": sub, "cells": cells, "plays": plays}

    tables = [{"title": "Changed after your review", "lede": "The first Mac button is what the game now plays. The others are the recordings it was weighed against.", "cols": list(KINDS) + ["mac"],
               "rows": [make(r) for r in REVIEWED]}]
    for title, lede, rows in GROUPS:
        tables.append({"title": title, "lede": lede, "cols": list(KINDS) + ["mac"], "rows": [make(r) for r in rows]})

    words = []
    for n, word in enumerate(SPEECH):
        f = glob.glob(os.path.join(a.speech, "%d-*.wav" % (n + 1)))
        words.append({"key": "speech-%d" % (n + 1), "title": word.capitalize(), "sub": "", "plays": "Mac %d" % (1000 + n),
                      "cells": {"dos": [[add("word-%d" % (n + 1), f[0], seconds(f[0])), ""]], "mac": [mac(1000 + n)]}})
    tables.append({"title": "The nine spoken words", "lede": "The pieces the radio calls are built from. The DOS clips are the speech file itself, at full volume and its own 8,000 samples a second, so they are louder and slightly higher than any driver plays them.",
                   "cols": ["dos", "mac"], "rows": words})
    tables.append({"title": "Every other Mac recording, and where it is used",
                   "lede": "With the nine words above, these are all 33 recordings in the Mac version. The game plays all of them except 324, and 500 because the engine stays with DOS.",
                   "cols": ["mac"], "rows": [{"key": "mac-%d" % r, "title": "%d: %s" % (r, MAC_NAMES[r]), "sub": MAC_USE[r], "cells": {"mac": [mac(r)]}, "plays": ""} for r in MAC_NAMES]})

    keys = [r["key"] for t in tables for r in t["rows"]]
    assert len(keys) == len(set(keys)), "a row key is used twice"
    shown = {int(k[4:]) for k in keys if k.startswith("dos-")}
    rest = [i for i in range(46) if i not in shown]
    if rest != [0, 1, 2, 21, 22, 23, 40]:
        raise SystemExit("DOS ids without a row: %s" % rest)
    data = {"tables": tables, "clips": clips}
    template = open(os.path.join(HERE, "sound_board_template.html"), encoding="utf-8").read()
    html = template.replace("/*__DATA__*/", json.dumps(data, separators=(",", ":")).replace("<", "\\u003c"))
    with open(a.out, "w", encoding="utf-8") as f:
        f.write(html)
    shutil.rmtree(tmp, ignore_errors=True)
    print("%d clips, %d rows in %d tables; %.1f MB" % (len(clips), len(keys), len(tables), len(html) / 1e6))


if __name__ == "__main__":
    sys.exit(main())
