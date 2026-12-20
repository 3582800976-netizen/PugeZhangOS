#!/usr/bin/env python3
"""Boot the course Lab 9 programs and interact with the OS over QEMU serial."""

import argparse
import contextlib
import os
from pathlib import Path
import re
import select
import shutil
import signal
import subprocess
import tempfile
import time


LAB = Path(__file__).resolve().parents[1]
COURSE = LAB
DONE = b"[lab9] init child exit=0"
PROMPT = b"pgos$ "
CASES = ("test_1", "test_2", "test_3", "test_4", "test_extra_io", "test_extra_mem", "test_extra_diag", "demo", "shell")


def need(condition, message):
    if not condition:
        raise RuntimeError(message)


def boot(work, image, program, cpus, dialogue):
    argv = ["make", "--no-print-directory", "-j2", "run", f"CPUNUM={cpus}",
            f"INIT_PROGRAM={"shell" if program == "demo" else program}", f"DISKIMG={image}"]
    if program == "demo" and os.environ.get("STORAGE") == "ram":
        argv[3] = "demo"
    process = subprocess.Popen(argv, cwd=work, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, start_new_session=True, bufsize=0)
    buffer = bytearray()
    pending = iter(dialogue)
    item = next(pending, None)
    cursor = 0
    deadline = time.monotonic() + 60
    try:
        while time.monotonic() < deadline:
            while item is not None:
                marker, input_line = item
                position = buffer.find(marker, cursor)
                if position < 0:
                    break
                cursor = position + len(marker)
                with contextlib.suppress(BrokenPipeError):
                    process.stdin.write(input_line + b"\n")
                    process.stdin.flush()
                item = next(pending, None)
            if (DONE in buffer and item is None) or b"panic! " in buffer or b"init child failed" in buffer:
                break
            ready, _, _ = select.select([process.stdout], [], [], 0.2)
            if ready:
                chunk = os.read(process.stdout.fileno(), 16384)
                if not chunk:
                    break
                buffer.extend(chunk)
    finally:
        if process.poll() is None:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(process.pid, signal.SIGTERM)
        try:
            tail, _ = process.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(process.pid, signal.SIGKILL)
            tail, _ = process.communicate(timeout=3)
        buffer.extend(tail)
    return buffer.decode(errors="replace").replace("\r", "")


def inputs(case):
    if case == "test_1":
        return [(b"INPUT: ", b"line from qemu")]
    if case == "test_4":
        return [(f"Q{i}: ".encode(), question) for i, question in enumerate(
            (b"Hello", b"Guess who I am", b"How many free memory left", b"Good job"), 1)]
    if case == "demo":
        return [(PROMPT, command) for command in (b"diag", b"memview", b"memview 2 4 3", b"memview 17", b"memview", b"exit")]
    if case == "shell":
        commands = (b"help", b"pwd", b"ls", b"mkdir workdir", b"cd workdir", b"pwd",
                    b"/test_2", b"link /ABC.txt sample", b"ls", b"cat sample", b"exit")
        return [(PROMPT, command) for command in commands]
    if case == "shell-remount":
        return [(PROMPT, command) for command in (b"cd workdir", b"pwd", b"ls", b"cat sample", b"exit")]
    return []


def check(case, cpus, raw):
    log = raw.replace("\0", "")
    need(DONE.decode() in log and "panic! " not in log, "program did not exit successfully")
    need(all(f"cpu {i} is booting" in log for i in range(cpus)), "missing hart startup")
    need("[lab9] filesystem ready" in log, "file system did not initialize")
    if case == "test_1":
        for index, text in enumerate(("test_1", "111", "222", "333")):
            need(f"arg {index} = {text}" in log, "ELF argument mismatch")
        need("OUTPUT: line from qemu" in log and "ERROR: line from qemu" in log, "console echo mismatch")
    tail = "498:ABCDEFGHIJKLMNOPQRST 499:ABCDEFGHIJKLMNOPQRST "
    if case == "test_2":
        need("read data = " + tail in log and "ABC.txt" in log, "file seek/readback mismatch")
    if case == "test_3":
        need("/new_workdir/2025_12_22/19:00" in log and "read data = hello world!" in log,
             "relative path or hard link did not work")
        need(log.count("name = link.txt") == 1 and log.count("name = new_workdir") == 1,
             "link or directory did not disappear after unlink")
    if case == "test_4":
        need(re.search(r"(?:0 ){32}\n", log) is not None, "zero device data mismatch")
        for text in ("Hi, I am gpt0!", "name is test_4.", "free pages in kernel space", "Thanks for your kind words!"):
            need(text in log, f"device answer missing: {text}")
    if case == "test_extra_io":
        need("[lab9-edge] PASS" in log, "descriptor or exec edge check missing")
    if case == "test_extra_mem":
        need("[mem-edge] PASS" in log and "[mem-edge] FAIL" not in log, "memory edges failed")
    if case == "test_extra_diag":
        need("[diag-edge] PASS" in log and "[diag-edge] FAIL" not in log, "diagnostic edges failed")
        records = re.findall(r"\[syscall\] unsupported pid=(\d+) nr=(0x[0-9a-f]+) pc=(0x[0-9a-f]+)", log)
        need(len(records) == 3 and len({p for p, _, _ in records}) == 2,
             "diagnostic fork/exec quota mismatch")
        need(all(int(n, 16) == 0x7fffffff and int(pc, 16) >= 0x1000 for _, n, pc in records), "bad diagnostic fields")
    if case == "demo":
        for mode, status in (("fallback", 0), ("required", 1), ("dup", 0)):
            need(re.search(rf"\[diag\] {mode} pid=\d+ exit={status}", log), "diagnostic outcome mismatch")
        need("[diag] PASS" in log and log.count("[memview] PASS") == 3, "demo did not complete")
        rows = re.findall(r"\[(first|best)\] \+(\d+) (OK|NO)\s+([.#]{16})  free=(\d+) gaps=(\d+) largest=(\d+)", log)
        # Each tuple checks the actual page map and its derived statistics.
        expected = [
            ('first','3','OK','###...##...#####','6','2','3'),
            ('first','5','NO','###...##...#####','6','2','3'),
            ('best','3','OK','......##########','6','1','6'),
            ('best','5','OK','#####.##########','1','1','1'),
            ('first','2','OK','##....##...#####','7','2','4'),
            ('first','4','OK','########...#####','3','1','3'),
            ('first','3','OK','################','0','0','0'),
            ('best','2','OK','......####.#####','7','2','6'),
            ('best','4','OK','####..####.#####','3','2','2'),
            ('best','3','NO','####..####.#####','3','2','2')]
        need(rows == expected + expected[:4], "memory strategy comparison mismatch")
        need("usage: memview" in log and "FAIL" not in log, "invalid argument or demo failed")
        need(log.count("[syscall] unsupported") == 2, "diagnostic output count mismatch")
    if case in ("shell", "shell-remount"):
        need("/workdir\n" in log and "sample\n" in log and "499:ABCDEFGHIJKLMNOPQRST " in log,
             "shell path, link, or file readback missing")
        need("exec failed" not in log and "cat: " not in log, "shell command error")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--case", choices=CASES, action="append")
    parser.add_argument("--logs", type=Path)
    options = parser.parse_args()
    if options.logs:
        options.logs.mkdir(parents=True, exist_ok=True)
    results = []
    for case in options.case or CASES:
        with tempfile.TemporaryDirectory(prefix=f"pgos-lab9-{case}-") as directory:
            work = Path(directory) / "course"
            shutil.copytree(COURSE, work, ignore=shutil.ignore_patterns("target", ".DS_Store"))
            image = Path(directory) / "disk.img"
            runs = [(case, 1), (case, 2)] if case == "test_1" else [(case, 2)]
            if case == "shell":
                runs.append(("shell-remount", 2))
            for name, cpus in runs:
                label = f"{name}-cpu{cpus}"
                print(f"{label}: running", flush=True)
                serial = boot(work, image, case, cpus, inputs(name))
                if options.logs:
                    (options.logs / f"{label}.log").write_text(serial.replace("\0", ""))
                try:
                    check(name, cpus, serial)
                except RuntimeError as error:
                    print(serial[-8000:].replace("\0", ""))
                    raise SystemExit(f"{label}: FAIL: {error}") from error
                results.append(f"{label}: PASS")
                print(results[-1], flush=True)
    results.append("summary failures=0")
    print(results[-1])
    if options.logs:
        (options.logs / "summary.txt").write_text("\n".join(results) + "\n")


if __name__ == "__main__":
    main()
