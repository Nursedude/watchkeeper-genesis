#!/usr/bin/env python3
"""The Python tools against a pretend board (a pseudo-terminal). No hardware."""
import contextlib
import io
import os
import pathlib
import pty
import sys
import tempfile
import threading
import time
import unittest
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import log_board  # noqa: E402
import read_board  # noqa: E402
import set_rtc  # noqa: E402


class Port(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.board, slave = pty.openpty()
        self.addCleanup(os.close, self.board)
        self.addCleanup(os.close, slave)
        self.port = f"{tmp.name}/usb-Maker_unit_AA:BB:CC-if00"
        os.symlink(os.ttyname(slave), self.port)
        boards = pathlib.Path(tmp.name, "boards")
        boards.write_text("aa:bb:cc  # bench\n")
        old = read_board.BY_ID, read_board.BOARDS
        read_board.BY_ID, read_board.BOARDS = tmp.name + "/", str(boards)
        self.addCleanup(lambda: (setattr(read_board, "BY_ID", old[0]), setattr(read_board, "BOARDS", old[1])))

    def run_tool(self, tool, *args):
        argv, out = sys.argv, io.StringIO()
        sys.argv = ["tool", *args]
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                return tool.main(), out.getvalue()
        finally:
            sys.argv = argv

    def test_reads_lines(self):
        threading.Timer(0.3, os.write, (self.board, b'{"seq":1}\n')).start()
        rc, out = self.run_tool(read_board, self.port, "1")
        self.assertEqual((rc, out), (0, '{"seq":1}\n'))

    def test_silence_is_unknown(self):
        self.assertEqual(self.run_tool(read_board, self.port, "0.5")[0], 2)

    def test_second_program_is_refused(self):
        fd = read_board.open_port(self.port)
        started = time.monotonic()
        rc, out = self.run_tool(read_board, self.port, "5")
        self.assertEqual(rc, 1)
        self.assertIn("in use", out)
        self.assertLess(time.monotonic() - started, 2)
        with self.assertRaises(read_board.InUse):
            read_board.open_port(self.port)
        os.close(fd)
        os.close(read_board.open_port(self.port))  # free again

    def test_keeps_going_when_the_port_is_busy_after_a_reset(self):
        real, calls = read_board.open_port, []

        def after_a_reset(port):
            calls.append(port)
            if len(calls) == 1:
                return os.open(os.devnull, os.O_RDONLY)  # reads as closed at once, like a reset
            if len(calls) < 4:
                raise read_board.InUse("in use")
            return real(port)

        read_board.open_port = after_a_reset
        self.addCleanup(setattr, read_board, "open_port", real)
        threading.Timer(1.0, os.write, (self.board, b'{"seq":2}\n')).start()
        rc, out = self.run_tool(read_board, self.port, "2")
        self.assertEqual(rc, 0)
        self.assertIn('{"seq":2}', out)

    def test_clock_setter_says_so_when_the_board_is_gone(self):
        os.unlink(self.port)
        real = set_rtc.subprocess.run
        set_rtc.subprocess.run = lambda *a, **k: type("R", (), {"stdout": "yes\n"})()
        self.addCleanup(setattr, set_rtc.subprocess, "run", real)
        rc, out = self.run_tool(set_rtc, self.port)
        self.assertEqual(rc, 2)
        self.assertIn("could not open", out)

    def test_a_line_with_its_middle_missing_is_not_whole(self):
        # v0.5 as first built sent this one: valid JSON, with two times run together.
        spliced = ('{"v":"0.5","seq":70,"time":{"st":"ok","utc":"2026-12-29T12026-12-29T12:25:52"},'
                   '"ui":{"page":0,"turns":0,"presses":0},"crc":"%s"}')
        body = '{"v":"0.5","seq":70,"time":{"st":"ok","utc":"2026-12-29T12:25:50.00Z"},"rtc":{"time":"2026-12-29T12:25:52"},"ui":{"page":0,"turns":0,"presses":0}'
        crc = f"{zlib.crc32(body.encode()):08x}"
        self.assertEqual(read_board.damage(f'{body},"crc":"{crc}"}}'), "")
        self.assertIn("checksum", read_board.damage(spliced % crc))
        self.assertIn("no checksum", read_board.damage('{"v":"0.4","seq":1}'))
        self.assertIn("not JSON", read_board.damage(f'{body[:80]}'))

    def test_no_single_cut_gets_a_false_line_accepted(self):
        # Two lines back to back, and every way to lose one piece of them. The first checksum
        # ends in 4 on purpose: cut right, it leaves {"v":"0.4"}, which looks like old firmware.
        def sealed(body):
            return f'{body},"crc":"{zlib.crc32(body.encode()):08x}"}}'

        def body(n):
            return ('{"v":"0.5","seq":%d,"reset":"usb reset","time":{"st":"ok","utc":"2026-12-29T12:25:50.00Z"},'
                    '"power":{"v":5.020,"a":1.2},"rtc":{"time":"2026-12-29T12:25:52"}' % n)

        n = next(i for i in range(1000) if sealed(body(i)).endswith('4"}'))
        good = {sealed(body(n)), sealed(body(n + 1))}
        text = f"{sealed(body(n))}\r\n{sealed(body(n + 1))}\r\n"
        for line in good:
            self.assertIn("board", log_board.entry(line))
        accepted = set()
        for a in range(len(text)):
            for b in range(a + 1, len(text) + 1):
                for line in (text[:a] + text[b:]).split("\n"):
                    if line.strip() not in good and "board" in log_board.entry(line):
                        accepted.add(line.strip())
        self.assertEqual(accepted, set())

    def test_a_line_without_a_checksum_is_kept_as_text(self):
        for line in ('{"v":"0.4","seq":1}', '{"setrtc":"ok","wrote":true,"readback":true}', ""):
            got = log_board.entry(line + "\r\n")
            self.assertNotIn("board", got)
            self.assertEqual(got["unparsed"], line)
            self.assertTrue(got["why"])

    def test_a_board_not_on_the_list_is_refused(self):
        for tool in (read_board, set_rtc):
            rc, out = self.run_tool(tool, self.port.replace("AA:BB:CC", "AA:BB:DD"))
            self.assertEqual(rc, 1)
            self.assertIn("REFUSED", out)


if __name__ == "__main__":
    unittest.main()
