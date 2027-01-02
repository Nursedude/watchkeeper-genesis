#!/usr/bin/env python3
"""The Python tools against a pretend board (a pseudo-terminal). No hardware."""
import contextlib
import io
import json
import os
import pathlib
import pty
import select
import sys
import tempfile
import threading
import time
import unittest
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import get_saved  # noqa: E402
import log_board  # noqa: E402
import read_board  # noqa: E402
import set_rtc  # noqa: E402


class PortCase(unittest.TestCase):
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


class Port(PortCase):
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
        for tool in (read_board, set_rtc, get_saved):
            rc, out = self.run_tool(tool, self.port.replace("AA:BB:CC", "AA:BB:DD"), "5")
            self.assertEqual(rc, 1)
            self.assertIn("REFUSED", out)


class Saved(PortCase):
    """get_saved.py against a pretend board that keeps some readings."""

    def board_with(self, numbers, lose=(), spoil=(), newest=None, silent=False, clear="ok", joins=(), c=21.6, **counts):
        def seal(d):
            body = json.dumps(d, separators=(",", ":"))[:-1]
            return f'{body},"crc":"{zlib.crc32(body.encode()):08x}"}}\r\n'.encode()

        self.asked, stop, board = [], threading.Event(), self.board

        def play():
            buf = b""
            while not stop.is_set():
                if not select.select([board], [], [], 0.05)[0]:
                    continue
                buf += os.read(board, 4096)
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    word = line.decode().split()
                    if not word:
                        continue
                    self.asked.append(" ".join(word))
                    if word[0] == "CLEARSAVED" and int(word[1]) != max(numbers, default=0):
                        os.write(board, b'{"clearsaved":"refused"}\r\n')
                        continue
                    if word[0] == "CLEARSAVED":
                        os.write(board, b'{"clearsaved":"%s"}\r\n' % clear.encode())
                        continue
                    send = [n for n in numbers if n > int(word[1])]
                    top = max(numbers, default=0)
                    if joins:
                        numbers.append(joins.pop())      # saved while we were sending
                    for n in send:
                        os.write(board, seal({"seq": n, "up_ms": n * 1000}))   # the live line goes on in between
                        if n not in lose:
                            text = seal({"saved": {"n": n, "env": {"c": c}}})
                            os.write(board, text.replace(b"21.6", b"2") if n in spoil else text)
                    if not silent:
                        end = {"st": "ok", "after": int(word[1]), "newest": top if newest is None else newest, "sent": len(send), "damaged": 0, "other_version": 0, "unread": 0}
                        os.write(board, seal({"saved_end": {**end, **counts}}))

        t = threading.Thread(target=play)
        t.start()
        self.addCleanup(lambda: (stop.set(), t.join()))
        self.out = os.path.join(os.path.dirname(self.port), "saved.jsonl")

    def numbers(self):
        if not os.path.exists(self.out):
            return []
        with open(self.out) as f:
            return [json.loads(t)["saved"]["n"] for t in f]

    def test_fetches_all_then_only_what_is_new(self):
        have = [3, 4, 5]
        self.board_with(have)
        self.assertEqual(self.run_tool(get_saved, self.port, self.out)[0], 0)
        have.append(6)
        self.assertEqual(self.run_tool(get_saved, self.port, self.out)[0], 0)
        self.assertEqual(self.numbers(), [3, 4, 5, 6])
        self.assertEqual(self.asked, ["SAVED 0", "SAVED 0"])

    def test_asks_again_only_for_the_last_ones_it_has(self):
        have = list(range(1, 101))
        self.board_with(have)
        self.run_tool(get_saved, self.port, self.out)
        have.append(101)
        rc, out = self.run_tool(get_saved, self.port, self.out)
        self.assertEqual((rc, self.numbers(), self.asked), (0, list(range(1, 102)), ["SAVED 0", "SAVED 40"]))
        self.assertIn("1 new readings arrived, 60 were", out)

    def file_with(self, numbers, c=21.6, newline=True):
        text = ""
        for n in numbers:
            body = json.dumps({"saved": {"n": n, "env": {"c": c}}}, separators=(",", ":"))[:-1]
            text += f'{body},"crc":"{zlib.crc32(body.encode()):08x}"}}\n'
        pathlib.Path(self.out).write_text(text if newline else text[:-1])
        return pathlib.Path(self.out).read_text()

    def test_other_readings_under_the_same_numbers_are_refused_and_never_cleared(self):
        for flags in ([], ["--then-clear"]):
            with self.subTest(flags):
                self.setUp()
                self.board_with(list(range(1, 31)), c=19.9)
                was = self.file_with(range(1, 21))
                rc, out = self.run_tool(get_saved, self.port, self.out, *flags)
                self.assertEqual((rc, pathlib.Path(self.out).read_text(), self.asked), (1, was, ["SAVED 0"]))
                self.assertIn("number 1 is not the one in the file", out)

    def test_a_reading_the_file_never_had_is_not_cleared(self):
        self.board_with(list(range(1, 200)))
        was = self.file_with([1] + list(range(3, 200)))       # number 2 is missing, far below the last 60
        rc, _ = self.run_tool(get_saved, self.port, self.out, "--then-clear")
        self.assertEqual((rc, pathlib.Path(self.out).read_text(), self.asked), (1, was, ["SAVED 0"]))

    def test_a_store_that_did_not_open_is_not_complete_and_never_cleared(self):
        for st in ("failed", "off"):
            for flag in ("--then-clear", "--erase-unknown"):
                with self.subTest((st, flag)):
                    self.setUp()
                    self.board_with([1, 2], st=st)
                    rc, out = self.run_tool(get_saved, self.port, self.out, flag)
                    self.assertEqual((rc, self.numbers(), self.asked), (2, [1, 2], ["SAVED 0"]))
                    self.assertIn("may hold more", out)

    def test_after_a_clear_the_same_file_goes_on(self):
        self.board_with([21, 22])
        self.file_with(range(1, 21))
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 0)
        self.assertEqual((self.numbers(), self.asked), (list(range(1, 23)), ["SAVED 0", "CLEARSAVED 22"]))

    def test_a_file_without_its_last_newline_keeps_its_lines_apart(self):
        self.board_with([1, 2, 3])
        self.file_with([1, 2], newline=False)
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 0)
        self.assertEqual(self.numbers(), [1, 2, 3])

    def test_what_did_not_reach_the_disk_is_not_cleared(self):
        real, get_saved.add = get_saved.add, lambda path, got: real(path, got[:-1])
        self.addCleanup(setattr, get_saved, "add", real)
        self.board_with([1, 2])
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 2)
        self.assertEqual(self.asked, ["SAVED 0"])

    def test_one_lost_or_damaged_on_the_way_is_not_complete_and_never_cleared(self):
        for fault in ({"lose": [2]}, {"spoil": [2]}):
            with self.subTest(fault):
                self.setUp()
                self.board_with([1, 2, 3], **fault)
                rc, out = self.run_tool(get_saved, self.port, self.out, "--then-clear")
                self.assertEqual((rc, self.numbers(), self.asked), (2, [], ["SAVED 0"]))
                self.assertIn("NOT COMPLETE", out)

    def test_a_board_that_stops_is_not_complete(self):
        old, get_saved.QUIET = get_saved.QUIET, 0.5
        self.addCleanup(setattr, get_saved, "QUIET", old)
        self.board_with([1, 2], silent=True)
        rc, _ = self.run_tool(get_saved, self.port, self.out, "--then-clear")
        self.assertEqual((rc, self.numbers(), self.asked), (2, [], ["SAVED 0"]))

    def test_clears_with_the_newest_number_only_when_all_is_in_the_file(self):
        self.board_with([1, 2])
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 0)
        self.assertEqual((self.numbers(), self.asked), ([1, 2], ["SAVED 0", "CLEARSAVED 2"]))

    def test_a_reading_saved_meanwhile_is_fetched_before_the_clear(self):
        self.board_with([1, 2], joins=[3])
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 0)
        self.assertEqual((self.numbers(), self.asked), ([1, 2, 3], ["SAVED 0", "CLEARSAVED 2", "SAVED 0", "CLEARSAVED 3"]))

    def test_a_refused_clear_is_said(self):
        self.board_with([1, 2], clear="refused")
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 2)

    def test_does_not_clear_what_it_could_not_read(self):
        for fault in ("other_version", "unread"):
            with self.subTest(fault):
                self.setUp()
                self.board_with([1, 2], **{fault: 4})
                self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--then-clear")[0], 2)
                self.assertEqual(self.asked, ["SAVED 0"])

    def test_something_else_in_the_flash_takes_its_own_word(self):
        self.board_with([], st="not_ours", damaged=900)
        for flags, rc, asked in (([], 2, ["SAVED 0"]), (["--then-clear"], 2, ["SAVED 0"] * 2), (["--erase-unknown"], 0, ["SAVED 0"] * 3 + ["CLEARSAVED 0"])):
            self.assertEqual((self.run_tool(get_saved, self.port, self.out, *flags)[0], self.asked), (rc, asked))

    def test_erase_unknown_does_not_erase_readings(self):
        self.board_with([1, 2])
        self.assertEqual(self.run_tool(get_saved, self.port, self.out, "--erase-unknown")[0], 0)
        self.assertEqual(self.asked, ["SAVED 0"])

    def test_another_board_or_another_file_is_refused(self):
        self.board_with([1, 2])
        pathlib.Path(self.out).write_text('{"note":"mine"}\n')
        self.assertEqual(self.run_tool(get_saved, self.port, self.out)[0], 1)
        self.assertEqual(pathlib.Path(self.out).read_text(), '{"note":"mine"}\n')
        body = '{"saved":{"n":90}'
        pathlib.Path(self.out).write_text(f'{body},"crc":"{zlib.crc32(body.encode()):08x}"}}\n')
        rc, out = self.run_tool(get_saved, self.port, self.out, "--then-clear")
        self.assertEqual((rc, self.numbers(), self.asked), (1, [90], ["SAVED 0"]))


if __name__ == "__main__":
    unittest.main()
