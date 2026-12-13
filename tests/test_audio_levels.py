import shutil
import sys
import tempfile
import unittest
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
try:
    import numpy as np
except ImportError:
    raise unittest.SkipTest("audio levels require NumPy")
import audio_levels as audio


class AudioLevels(unittest.TestCase):
    def test_dc_and_stereo(self):
        x = np.tile([16384, -16384], (1001, 1))
        levels = audio.levels(x, 44100)
        self.assertEqual(levels["rms_dbfs"], -6.021)
        self.assertIsNone(levels["ac10_dbfs"])
        x[::2] *= -1
        self.assertAlmostEqual(audio.levels(x, 44100)["ac10_dbfs"], -6.021, places=3)

    def test_range_and_export(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "test.wav"
            x = np.array([[-32768, 32767], [123, -456]])
            self.assertEqual(audio.levels(x, 44100)["rail_samples"], 2)
            self.assertEqual(audio.levels(x, 44100)["over_range"], 0)
            with self.assertRaises(ValueError):
                audio.save(out, x * 2, 44100)
            audio.save(out, x, 44100)
            with wave.open(str(out)) as w:
                self.assertEqual(w.readframes(2), x.astype("<i2").tobytes())
            with self.assertRaises(FileExistsError):
                audio.save(out, x, 44100)

    @unittest.skipUnless(shutil.which("ffmpeg"), "86Box tap mixing needs ffmpeg")
    def test_tap_scale_and_timing(self):
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            for name, rate in (("sound", 48000), ("music", 49716)):
                x = np.zeros((rate * 2, 2), dtype="<i4")
                x[rate:] = [4096, -1024]
                x.tofile(base / ("reference." + name + ".pcm"))
            path = base / "reference.sound.pcm"
            samples, rate = audio.read(path, .95, 1.05)
            self.assertEqual((rate, samples.shape), (48000, (4800, 2)))
            np.testing.assert_allclose(samples[1200], [0, 0], atol=1)
            np.testing.assert_allclose(samples[3600], [8192, -2048], atol=1)
            with self.assertRaises(ValueError):
                audio.read(path, 1, 3)


if __name__ == "__main__":
    unittest.main()
