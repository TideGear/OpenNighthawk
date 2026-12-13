"""Report unnormalized stereo levels for aligned excerpts of a capture.

Use seconds relative to the start of the recording. Raw 86Box taps store
signed 16-bit amplitude units in signed 32-bit containers. Mix the two
emulation clocks on a common timeline before measuring or exporting.
"""
import argparse
import json
import math
from pathlib import Path
import subprocess
import wave

import numpy as np


def levels(x, rate):
    """x is frames by channels, in signed 16-bit units, before clipping."""
    def db(value):
        return round(20 * math.log10(value / 32768), 3) if value else None

    if not len(x):
        raise ValueError("empty measurement")
    x = x.astype(np.float64)
    # OPL can carry a large DC component during a spoken word. Report both
    # the original RMS and variation within 10 ms blocks. Never filter WAVs.
    bounds = np.rint(np.arange(0, len(x), rate / 100)).astype(int)
    bounds = bounds[bounds < len(x)]
    lengths = np.diff(np.append(bounds, len(x)))
    means = np.add.reduceat(x, bounds, axis=0) / lengths[:, None]
    ac = x - np.repeat(means, lengths, axis=0)
    return dict(frames=len(x), rms_dbfs=db(np.sqrt(np.mean(x*x))),
                ac10_dbfs=db(np.sqrt(np.mean(ac*ac))),
                peak_dbfs=db(np.max(np.abs(x))),
                rail_samples=int(np.count_nonzero((x <= -32768) | (x >= 32767))),
                over_range=int(np.count_nonzero((x < -32768) | (x > 32767))))


def tap(path, rate, start, end):
    i, j = round(start*rate), round(end*rate)
    if path.stat().st_size < j*8:
        raise ValueError(f"short tap {path}")
    return np.fromfile(path, dtype="<i4", count=2*(j-i), offset=i*8).reshape(-1, 2)


def read(path, start, end):
    if not 0 <= start < end:
        raise ValueError("invalid time range")
    if path.suffix == ".pcm":
        if not path.name.endswith(".sound.pcm"):
            raise ValueError("pass the 86Box .sound.pcm with its companion .music.pcm")
        music = path.with_name(path.name[:-10] + ".music.pcm")
        # Pad the requested interval so the resampler has both filter tails.
        first = max(0, math.floor(start) - 1)
        last = min(math.ceil(end) + 1, music.stat().st_size / (8*49716))
        fm = tap(music, 49716, first, last).astype("<f8")
        raw = subprocess.check_output(["ffmpeg", "-v", "error", "-f", "f64le",
            "-ar", "49716", "-ac", "2", "-i", "-", "-ar", "48000",
            "-f", "f64le", "-"], input=fm.tobytes())
        x = tap(path, 48000, start, end)
        pos = round((start-first)*48000)
        part = np.frombuffer(raw, "<f8").reshape(-1, 2)[pos:pos+len(x)]
        if len(part) != len(x):
            raise ValueError("short music tap")
        return x + part, 48000
    if path.suffix == ".raw":
        rate = 44100
        i, j = round(start*rate), round(end*rate)
        raw = np.fromfile(path, dtype="<i2", offset=i*4, count=(j-i)*2)
    else:
        fmt = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams",
            "a:0", "-show_entries", "stream=sample_rate,channels,codec_name",
            "-of", "json", str(path)])
        stream = json.loads(fmt)["streams"][0]
        if stream["channels"] != 2 or stream["codec_name"] != "pcm_s16le":
            raise ValueError("expected stereo PCM16")
        rate = int(stream["sample_rate"])
        i, j = round(start*rate), round(end*rate)
        raw = np.frombuffer(subprocess.check_output(["ffmpeg", "-v", "error",
            "-i", str(path), "-map", "0:a:0", "-af",
            f"atrim=start_sample={i}:end_sample={j}", "-f", "s16le", "-"]), "<i2")
    if len(raw) != 2*(j-i):
        raise ValueError(f"short recording {path}")
    return raw.reshape(-1, 2), rate


def save(path, x, rate):
    pcm = np.rint(x)
    if np.any((pcm < -32768) | (pcm > 32767)):
        raise ValueError("export would clip")
    with path.open("xb") as out, wave.open(out, "wb") as w:
        w.setparams((2, 2, rate, len(x), "NONE", ""))
        w.writeframes(pcm.astype("<i2").tobytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("start", type=float)
    parser.add_argument("end", type=float)
    parser.add_argument("--wav", type=Path)
    args = parser.parse_args()
    samples, rate = read(args.source, args.start, args.end)
    print(json.dumps(dict(rate=rate, **levels(samples, rate))))
    if args.wav:
        save(args.wav, samples, rate)


if __name__ == "__main__":
    main()
