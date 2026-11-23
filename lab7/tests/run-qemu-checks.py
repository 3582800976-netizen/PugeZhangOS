#!/usr/bin/env python3
"""Run the Lab 7 guide's three C programs and check their serial output."""

import argparse
import contextlib
import os
from pathlib import Path
import re
import select
import shutil
import signal
import struct
import subprocess
import tempfile
import time


LAB = Path(__file__).resolve().parents[1]
COURSE = LAB / "course"
PAGE = 4096
BITMAP_LINES = re.compile(r"(data|inode) bitmap alloced bits:\n(.*?)over!", re.S)
CACHE_STATES = re.compile(
    r"state-(\d) buffer_cache information:\n1\.active list:\n(.*?)over!\n"
    r"2\.inactive list:\n(.*?)over!", re.S
)
CACHE_ENTRY = re.compile(r"buffer (\d+)\(ref = (\d+)\): page\(pa = .*?\) -> block\[(-?\d+)\]")


def expect(condition, message):
    if not condition:
        raise RuntimeError(message)


def finished(case, log):
    if case == "superblock":
        return "hello, world!" in log
    if case == "bitmap":
        return len(BITMAP_LINES.findall(log)) == 5
    if case == "buffer":
        return len(CACHE_STATES.findall(log)) == 6
    if case == "truncated-disk":
        return "fs_init: disk smaller than superblock" in log
    return "lab7-guard: PASS" in log or "lab7-guard: FAIL" in log


def run_qemu(work, image, program, cpus, case):
    command = ["make", "--no-print-directory", "run", f"CPUNUM={cpus}",
               f"USER_SOURCE={program}", f"DISKIMG={image}"]
    if case != "superblock" or cpus == 1:
        command.append("CACHE_BUFFERS=8")
    output = bytearray()
    process = subprocess.Popen(command, cwd=work, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               start_new_session=True, bufsize=0)
    deadline = time.monotonic() + 30
    try:
        while time.monotonic() < deadline:
            if finished(case, output.decode(errors="replace").replace("\r", "")):
                break
            readable, _, _ = select.select([process.stdout], [], [], 0.2)
            if readable:
                chunk = os.read(process.stdout.fileno(), 16384)
                if not chunk:
                    break
                output.extend(chunk)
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
        output.extend(tail)
    return output.decode(errors="replace").replace("\r", "")


def check(case, cpus, log, disk):
    expect(finished(case, log), "expected end of serial output not found")
    if case == "truncated-disk":
        expect("hello, world!" not in log, "started user code with a truncated disk")
        return
    expect(not re.search(r"panic[!:]|failed to start cpu", log), "kernel failed")
    for hart in range(cpus):
        expect(f"cpu {hart} is booting with OpenSBI!" in log, f"hart {hart} not seen")
    with disk.open("rb") as image:
        superblock = struct.unpack("<12I", image.read(48))
        magic, size, blocks, inodes, ib, iblen, ip, iplen, db, dblen, data, data_len = superblock
        expect(magic == 0x12341234 and size == PAGE, "wrong disk superblock")
        expect(blocks * size == disk.stat().st_size, "wrong disk image size")
        expect((ib, ib + iblen, ip + iplen, db + dblen, data + data_len)
               == (1, ip, db, data, blocks), "wrong disk region boundaries")
        expect("disk layout information:" in log and "block size = 4096 Byte" in log,
               "kernel did not read the disk layout")
        expect(f"5. data region:  block[{data} - {blocks - 1}]" in log,
               "kernel printed a different layout from disk")
        if case == "buffer":
            image.seek(5000 * PAGE)
            expect(image.read(10) == b"ABCDEFGH\n\0", "disk write did not reach the image")
        if case == "bitmap":
            for start, length in [(ib, iblen), (db, dblen)]:
                image.seek(start * PAGE)
                expect(not any(image.read(length * PAGE)), "freed bitmap bits stayed set on disk")
        if case == "guards":
            image.seek(((1 << 20) + 7) * PAGE)
            expect(image.read(1) == b"Z", "write above 4 GiB missing from host image")
    if case == "bitmap":
        printed = [(name, [int(x) for x in numbers.split()])
                   for name, numbers in BITMAP_LINES.findall(log)]
        expected = [("data", list(range(data, data + 20))),
                    ("data", list(range(data + 1, data + 20, 2))), ("data", []),
                    ("inode", list(range(20))), ("inode", [])]
        expect(printed == expected and inodes >= 20, f"wrong bitmap allocation: {printed}")
    elif case == "buffer":
        expect("write data: ABCDEFGH\nread data: ABCDEFGH\n" in log, "wrong readback")
        states = CACHE_STATES.findall(log)
        expected = [([], [0]), ([], [5000, 0]), ([], [5000]),
                    ([5000, 5003, 5007, 5002, 5004], []),
                    ([5003, 5002], [5004, 5000, 5007]), ([5003, 5002], [])]
        for step, ((number, active, inactive), (wanted_active, wanted_inactive)) in enumerate(
                zip(states, expected), start=1):
            active = [(int(index), int(ref), int(block))
                      for index, ref, block in CACHE_ENTRY.findall(active)]
            inactive = [(int(index), int(ref), int(block))
                        for index, ref, block in CACHE_ENTRY.findall(inactive)]
            expect(int(number) == step and {index for index, _, _ in active + inactive}
                   == set(range(8)) and len(active + inactive) == 8,
                   f"state {number}: missing or duplicate cache entries")
            expect(all(ref == 1 for _, ref, _ in active)
                   and all(ref == 0 for _, ref, _ in inactive), f"state {number}: wrong references")
            expect([block for _, _, block in active] == wanted_active
                   and [block for _, _, block in inactive if block not in (-1, 4294967295)]
                   == wanted_inactive, f"state {number}: wrong LRU order")
    elif case == "guards":
        expect("lab7-guard: PASS" in log, "invalid inputs, cache pressure or exit cleanup failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--logs", type=Path, help="write complete build and serial logs here")
    args = parser.parse_args()
    if args.logs:
        args.logs.mkdir(parents=True, exist_ok=True)
    guide = (COURSE / "README.md").read_text(encoding="utf-8").split("## 测试用例", 1)[1]
    programs = re.findall(r"```c\n(.*?)\n```", guide, re.S)
    expect(len(programs) == 3, "course test programs changed")
    cases = dict(zip(("superblock", "bitmap", "buffer"), programs))
    cases["guards"] = (LAB / "tests" / "guards.c").read_text()
    cases["truncated-disk"] = cases["superblock"]
    lines = []
    for case, code in cases.items():
        for cpus in ((1, 2) if case == "superblock" else (2,)):
            label = f"{case}-cpu{cpus}"
            with tempfile.TemporaryDirectory(prefix=f"pgos-lab7-{label}-") as directory:
                work = Path(directory) / "course"
                shutil.copytree(COURSE, work, ignore=shutil.ignore_patterns("target", ".DS_Store"))
                program = work / "src" / "user" / "initcode.c"
                program.write_text(code + "\n", encoding="utf-8")
                disk = work / "target" / "qemu" / "disk.img"
                if case == "truncated-disk":
                    subprocess.run(["make", "--no-print-directory", "disk"], cwd=work,
                                   check=True, capture_output=True, text=True)
                    with disk.open("r+b") as image:
                        image.truncate(PAGE)
                log = run_qemu(work, disk, program.relative_to(work), cpus, case)
                if args.logs:
                    (args.logs / f"{label}.log").write_text(log, encoding="utf-8")
                try:
                    check(case, cpus, log, disk)
                except (RuntimeError, OSError, ValueError, struct.error) as error:
                    print(log[-7500:])
                    raise SystemExit(f"{label}: FAIL: {error}") from error
                line = f"{label}: PASS"
                print(line, flush=True)
                lines.append(line)
    print("summary failures=0")
    if args.logs:
        (args.logs / "summary.txt").write_text("\n".join(lines + ["summary failures=0", ""]))


if __name__ == "__main__":
    main()
