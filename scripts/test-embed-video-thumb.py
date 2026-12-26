#!/usr/bin/env python3
"""Tests for embed-video-thumb.py on small generated clips. Needs FFmpeg.

Run: python3 scripts/test-embed-video-thumb.py
"""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPT = Path(__file__).with_name("embed-video-thumb.py")
OLD = 1_577_836_800_123_456_789  # 2020-01-01, with sub-second digits


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-y", *map(str, args)], check=True)


class EmbedTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.shared = tempfile.TemporaryDirectory()
        cls.clips = Path(cls.shared.name)
        cls.plain = cls.clips / "plain.mp4"
        ffmpeg("-f", "lavfi", "-i", "testsrc2=s=160x120:r=10:d=2", "-f", "lavfi", "-i", "anullsrc=d=2",
               "-c:v", "libx264", "-c:a", "aac", "-movflags", "+faststart", cls.plain)
        ffmpeg("-f", "lavfi", "-i", "color=red:s=64x64", "-frames:v", "1", "-update", "1", cls.clips / "red.png")
        (cls.clips / "s.srt").write_text("1\n00:00:00,000 --> 00:00:01,000\nhi\n")
        (cls.clips / "chapters.txt").write_text(
            ";FFMETADATA1\n[CHAPTER]\nTIMEBASE=1/1\nSTART=0\nEND=1\ntitle=one\n"
            "[CHAPTER]\nTIMEBASE=1/1\nSTART=1\nEND=2\ntitle=two\n")

    @classmethod
    def tearDownClass(cls):
        cls.shared.cleanup()

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.input = self.root / "in"
        self.output = self.root / "out"
        self.input.mkdir()

    def clip(self, name, *args, source=None):
        path = self.input / name
        ffmpeg("-i", source or self.plain, *(args or ("-c", "copy")), path)
        os.utime(path, ns=(OLD, OLD))
        return path

    def script(self, *args, code=0):
        result = subprocess.run([sys.executable, SCRIPT, *map(str, args)], capture_output=True, text=True)
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def embed(self, source, expected, *args, media=()):
        """Runs the script on one video and checks what must hold for every output."""
        self.script(source, "--output-dir", self.output, *args)
        self.assertEqual([p.name for p in self.output.iterdir()], [expected])
        output = self.output / expected
        self.assertEqual(output.stat().st_mtime_ns, source.stat().st_mtime_ns)
        self.assertEqual(self.media(output, *media), self.media(source, *media))
        self.assertEqual(len(self.covers(output)), 1)
        return output

    def probe(self, path):
        return json.loads(subprocess.run(
            ["ffprobe", "-v", "error", "-show_streams", "-show_format", "-show_chapters", "-of", "json", path],
            check=True, capture_output=True, text=True).stdout)

    def covers(self, path):
        return [s for s in self.probe(path)["streams"] if s["disposition"]["attached_pic"]]

    def media(self, path, *args):
        """Hash of the audio and video, decoded so that it compares across containers."""
        return subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-map", "0:V", "-map", "0:a?", *args,
                               "-f", "streamhash", "-"], check=True, capture_output=True, text=True).stdout

    def test_formats_that_hold_a_cover_are_kept(self):
        for name, args in {
            "a.mp4": (), "a.m4v": (), "a.mkv": (), "A.MOV": (),
            "pcm.mov": ("-c:v", "copy", "-c:a", "pcm_s16le"),
            "prores.mov": ("-c:v", "prores_ks", "-c:a", "pcm_s16le"),  # not allowed in MP4
            "fragmented.mp4": ("-c", "copy", "-movflags", "frag_keyframe+empty_moov"),
            "fragmented.mov": ("-c", "copy", "-movflags", "frag_keyframe+empty_moov"),
        }.items():
            with self.subTest(name):
                # a fragmented file trims the decoded audio differently, so compare its packets
                self.embed(self.clip(name, *args), name,
                           media=("-c", "copy") if name.startswith("fragmented") else ())
                shutil.rmtree(self.output)

    def test_other_formats_become_mkv(self):
        for name, args in {
            "a.webm": ("-c:v", "libvpx", "-c:a", "libopus"),
            "a.avi": ("-c:v", "mpeg4", "-c:a", "mp3"),
            "a.3gp": (),
        }.items():
            with self.subTest(name):
                self.embed(self.clip(name, *args), "a.mkv")
                shutil.rmtree(self.output)

    def test_chapters_timecode_and_tags_survive(self):
        for name in ("a.mp4", "a.mov", "a.mkv"):
            with self.subTest(name):
                source = self.clip(name, "-i", self.clips / "chapters.txt", "-map", "0", "-map_chapters", "1",
                                   "-c", "copy", "-timecode", "01:00:00:00", "-metadata", "title=My clip",
                                   "-metadata", "com.custom=kept", "-movflags", "+use_metadata_tags")
                output = self.embed(source, name)
                before, after = self.probe(source), self.probe(output)
                self.assertEqual([c["tags"]["title"] for c in after["chapters"]], ["one", "two"])
                tags = {k.lower(): v for k, v in after["format"]["tags"].items()}
                self.assertEqual(tags["title"], "My clip")
                self.assertEqual(tags["com.custom"], "kept")
                if name != "a.mkv":
                    kinds = [[s["codec_tag_string"] for s in i["streams"] if s["codec_type"] == "data"]
                             for i in (before, after)]
                    self.assertIn("tmcd", kinds[0])
                    self.assertEqual(kinds[0], kinds[1])
                shutil.rmtree(self.output)

    def test_text_subtitles_survive(self):
        for name, expected, codec in (("a.mov", "a.mov", "mov_text"), ("a.3gp", "a.mkv", "subrip")):
            with self.subTest(name):
                source = self.clip(name, "-i", self.clips / "s.srt", "-map", "0", "-map", "1",
                                   "-c", "copy", "-c:s", "mov_text")
                output = self.embed(source, expected)
                self.assertIn(codec, [s.get("codec_name") for s in self.probe(output)["streams"]])
                shutil.rmtree(self.output)

    def test_replacing_a_cover_leaves_only_the_new_one(self):
        red = self.clips / "red.png"
        mkv = self.clip("a.mkv", "-c", "copy", "-attach", red, "-metadata:s:t", "mimetype=image/png",
                        "-metadata:s:t", "filename=my_cover.png")  # thumbgrid accepts this name
        self.assertEqual(self.covers(self.embed(mkv, "a.mkv", "--replace-cover"))[0]["codec_name"], "mjpeg")
        shutil.rmtree(self.output)
        mp4 = self.clip("a.mp4", "-i", red, "-map", "0", "-map", "1", "-c", "copy", "-disposition:v:1", "attached_pic")
        self.assertEqual(self.covers(self.embed(mp4, "a.mp4", "--replace-cover"))[0]["codec_name"], "mjpeg")
        shutil.rmtree(self.output)
        # misnamed, with a cover: a plain copy under the right name
        wrong = mp4.rename(self.input / "wrong.avi")
        self.script(wrong, "--output-dir", self.output)
        self.assertEqual((self.output / "wrong.mp4").read_bytes(), wrong.read_bytes())

    def test_videos_with_a_cover_are_skipped_unless_copying_all(self):
        self.clip("plain.mp4")
        cover = ("-i", self.clips / "red.png", "-map", "0", "-map", "1", "-c", "copy", "-disposition:v:1", "attached_pic")
        covered = self.clip("covered.mp4", *cover)
        text = self.script(self.input, "--output-dir", self.output)
        self.assertRegex(text, r"Skipped +\S+/covered\.mp4: already has a cover")
        self.assertEqual([p.name for p in self.output.iterdir()], ["plain.mp4"])
        shutil.rmtree(self.output)
        text = self.script(self.input, "--output-dir", self.output, "--copy-all")
        self.assertRegex(text, r"Copy as-is +\S+/covered\.mp4")
        self.assertEqual(sorted(p.name for p in self.output.iterdir()), ["covered.mp4", "plain.mp4"])
        copy = self.output / "covered.mp4"
        self.assertEqual(copy.read_bytes(), covered.read_bytes())
        self.assertEqual(copy.stat().st_mtime_ns, covered.stat().st_mtime_ns)

    def test_covers_are_shrunk_but_never_enlarged(self):
        for size, expected in (("160x120", (160, 120)), ("1280x720", (640, 360)), ("360x800", (288, 640))):
            with self.subTest(size):
                source = self.clip("a.mp4", "-vf", "scale=" + size.replace("x", ":"), "-c:a", "copy")
                cover = self.covers(self.embed(source, "a.mp4"))[0]
                self.assertEqual((cover["width"], cover["height"]), expected)
                shutil.rmtree(self.output)

    def test_links_are_skipped_and_reported(self):
        real = self.clip("real.mp4")
        elsewhere = self.root / "elsewhere.mp4"
        shutil.copy(real, elsewhere)
        (self.input / "soft.mp4").symlink_to(elsewhere)
        (self.input / "broken.mp4").symlink_to(self.root / "missing.mp4")
        os.link(elsewhere, self.input / "hard.mp4")
        text = self.script(self.input, "--output-dir", self.output)
        self.assertRegex(text, r"Skipped +\S+/soft\.mp4: symbolic link")
        self.assertRegex(text, r"Skipped +\S+/broken\.mp4: broken symbolic link")
        self.assertRegex(text, r"Skipped +\S+/hard\.mp4: hard link")
        self.assertRegex(text, r"Skipped +3\n")
        self.assertEqual([p.name for p in self.output.iterdir()], ["real.mp4"])
        # the same when named directly
        self.assertIn("symbolic link", self.script(self.input / "soft.mp4"))
        self.assertIn("hard link", self.script(self.input / "hard.mp4"))
        self.assertEqual(len(list(self.root.rglob("*.cover.*"))), 0)

    def test_contents_decide_what_is_a_video(self):
        self.clip("real.ts", "-c:v", "mpeg2video", "-c:a", "mp2")
        self.clip("tmp.mp4").rename(self.input / "no-extension")
        self.clip("tmp.mkv").rename(self.input / "wrong.avi")
        (self.input / "app.ts").write_text("export const greeting = 'héllo';\n")
        (self.input / "notes.txt").write_text("hello\n")
        (self.input / "data.bin").write_bytes(bytes(range(256)) * 40)
        shutil.copy(self.clips / "red.png", self.input / "picture")
        text = self.script(self.input, "--output-dir", self.output)
        self.assertRegex(text, r"Skipped +\S+/app\.ts: not a video")
        for quiet in ("notes.txt", "data.bin", "picture"):
            self.assertNotIn(quiet, text)
        self.assertEqual(sorted(p.name for p in self.output.iterdir()),
                         ["no-extension.mp4", "real.mkv", "wrong.mkv"])

    def test_a_batch_can_be_resumed(self):
        self.clip("good.mp4")
        bad = self.input / "bad.mp4"
        bad.write_bytes(self.plain.read_bytes()[:900])  # damaged: a failure, not a skip
        text = self.script(self.input, "--output-dir", self.output, code=1)
        self.assertRegex(text, r"Failed +\S+/bad\.mp4")
        first = (self.output / "good.mp4").stat()
        shutil.copy(self.plain, bad)
        self.assertIn("aborted", self.script(self.input, "--output-dir", self.output, code=1))
        text = self.script(self.input, "--output-dir", self.output, "--skip-existing")
        self.assertRegex(text, r"Skipped +\S+/good\.mp4: output exists")
        self.assertEqual((self.output / "good.mp4").stat().st_ino, first.st_ino)
        self.assertTrue((self.output / "bad.mp4").exists())


if __name__ == "__main__":
    unittest.main()
