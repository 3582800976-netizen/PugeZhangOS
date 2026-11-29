#!/usr/bin/env python3
"""Run the Lab 8 guide tests in isolated QEMU disk images."""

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
GUIDE_CASES = ("inode-life", "inode-data", "dentry", "path")


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def corrected_guide_tests():
    tests = (COURSE / "README.md").read_text().split("## 测试用例", 1)[1]
    bodies = re.findall(r"```c\n(.*?)\n```", tests, re.S)
    require(len(bodies) == 4, "expected four programs in the teacher's guide")
    cases = dict(zip(GUIDE_CASES, bodies, strict=True))
    large = cases["inode-data"]
    large, count = re.subn(r"big_src = pmem_alloc\(true\);\n(?:\s*assert\(pmem_alloc[^\n]*\n){4}",
                           "static char test_source[5 * PGSIZE];\n\tbig_src = test_source;\n", large)
    require(count == 1, "teacher's buffer fixture changed")
    large, count = re.subn(r"\tpmem_free\(\(uint64\)big_src[^\n]*\n", "", large)
    require(count == 5, "teacher's buffer cleanup changed")
    old = "inode_read_data(ip_1, cut_len * 10000 - 8"
    require(large.count(old) == 1, "teacher's large read changed")
    cases["inode-data"] = large.replace(old, "inode_read_data(ip_2, cut_len * 10000 - 8")
    return {name: re.sub(r"\bwhile\s*\(\s*1\s*\)\s*;\s*$", "", body)
            for name, body in cases.items()}


def instrument(fs, body, case):
    code = (COURSE / "src/kernel/fs/fs.c").read_text()
    end = "    inode_put(root);\n}"
    require(code.count(end) == 1, "fs_init test insertion point changed")
    code = code.replace(end, "    inode_put(root);\n    {\n" + body +
                        f'\n    }}\n    printf("[lab8-test] {case} PASS\\n");\n}}')
    fs.write_text(code)


def boot(work, image, cpus, marker, seconds):
    argv = ["make", "--no-print-directory", "-j2", "run", f"CPUNUM={cpus}",
            f"DISKIMG={image}"]
    output = bytearray()
    proc = subprocess.Popen(argv, cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, start_new_session=True, bufsize=0)
    deadline = time.monotonic() + seconds
    try:
        while time.monotonic() < deadline:
            if marker.encode() in output and all(f"cpu {i} is booting".encode() in output for i in range(cpus)):
                break
            ready, _, _ = select.select([proc.stdout], [], [], 0.2)
            if ready:
                data = os.read(proc.stdout.fileno(), 16384)
                if not data:
                    break
                output.extend(data)
                if b"panic! " in output:
                    break
    finally:
        if proc.poll() is None:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(proc.pid, signal.SIGTERM)
        try:
            tail, _ = proc.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(proc.pid, signal.SIGKILL)
            tail, _ = proc.communicate(timeout=3)
        output.extend(tail)
    return output.decode(errors="replace").replace("\r", "")


def expect_seed(image):
    with image.open("rb") as disk:
        disk.seek(PAGE)
        require(disk.read(2 * PAGE) == b"\x07" + bytes(2 * PAGE - 1), "inode bitmap did not return to seed")
        disk.seek(1027 * PAGE)
        require(disk.read(40 * PAGE) == b"\x7f" + bytes(40 * PAGE - 1), "data bitmap did not return to seed")
        disk.seek(3 * PAGE)
        root = struct.unpack("<4HI13I", disk.read(64))
        require(root[0] == 1 and root[4:6] == (256, 1067), "root inode changed")
        disk.seek(1068 * PAGE)
        require(disk.read(5200) == b"ABCDEFGHIJKLMNOPQRSTUVWXYZ" * 200, "ABCD.txt content changed")
        disk.seek(1070 * PAGE)
        require(disk.read(13000) == b"abcdefghijklmnopqrstuvwxyz" * 500, "abcd.txt content changed")


def validate(case, log, marker, cpus, image):
    require(marker in log and "panic! " not in log, "boot/test completion marker missing or kernel panicked")
    require(all(f"cpu {i} is booting" in log for i in range(cpus)), "missing hart startup")
    require("[lab8] root ready" in log, "root inode not validated")
    require("name = ABCD.txt" in log and "name = abcd.txt" in log, "seed directory entries missing")
    if case == "inode-life":
        chunks = re.findall(r"inode bitmap alloced bits:\n(.*?)over!", log, re.S)
        bits = [[int(x) for x in chunk.split()] for chunk in chunks]
        require(bits == [[0, 1, 2], [0, 1, 2, 3, 4], [0, 1, 2, 4], [0, 1, 2]],
                f"wrong inode ref/link transitions: {bits}")
    if case == "inode-data":
        require("read data: 1 2 3 4 5 6 7 8 9 0" in log, "small readback incorrect")
        require("size = 174940000" in log and "read data: GHABCDEF" in log, "large readback incorrect")
    if case == "dentry":
        require("read data: ABCDEFGHI" in log and "read data: abcdefghi" in log, "seed file read incorrect")
        require("new dentry offset = 256" in log and log.count("name = new_dir") == 1,
                "directory slot insertion/deletion incorrect")
    if case in ("path", "path-remount"):
        require("get a name = file.txt" in log and "read data: This is file context!" in log,
                "nested path read incorrect")
    if case in ("boot", "inode-life", "inode-data", "edges"):
        expect_seed(image)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    cases = ("boot", *GUIDE_CASES, "edges")
    parser.add_argument("--case", choices=cases, action="append", help="run only the selected case")
    parser.add_argument("--logs", type=Path, help="save build and serial logs")
    args = parser.parse_args()
    if args.logs:
        args.logs.mkdir(parents=True, exist_ok=True)
    bodies = corrected_guide_tests()
    bodies["edges"] = (LAB / "tests" / "edges.inc").read_text()
    # Re-read the hierarchy on a second boot with the same disk and without constructing it again.
    path_verify = bodies["path"]
    start = path_verify.index('\tchar *path =')
    bodies["path-remount"] = "inode_t *ip_4, *ip_5;\nchar tmp2[32];\n" + path_verify[start:]
    results = []
    for case in args.case or cases:
        with tempfile.TemporaryDirectory(prefix=f"pgos-lab8-{case}-") as temp:
            work = Path(temp) / "course"
            shutil.copytree(COURSE, work, ignore=shutil.ignore_patterns("target", ".DS_Store"))
            image = Path(temp) / "disk.img"
            fs = work / "src/kernel/fs/fs.c"
            runs = [(case, 1), (case, 2)] if case == "boot" else [(case, 2)]
            if case == "path":
                runs.append(("path-remount", 2))
            for name, cpus in runs:
                marker = "hello, world!"
                if name != "boot":
                    instrument(fs, bodies[name], name)
                    marker = f"[lab8-test] {name} PASS"
                label = f"{name}-cpu{cpus}"
                print(f"{label}: running", flush=True)
                log = boot(work, image, cpus, marker, 270 if name == "inode-data" else 35)
                if args.logs:
                    (args.logs / f"{label}.log").write_text(log)
                try:
                    validate(name, log, marker, cpus, image)
                except (RuntimeError, OSError, struct.error) as error:
                    print(log[-8500:])
                    raise SystemExit(f"{label}: FAIL: {error}") from error
                result = f"{label}: PASS"
                print(result, flush=True)
                results.append(result)
    results.append("summary failures=0")
    print(results[-1])
    if args.logs:
        (args.logs / "summary.txt").write_text("\n".join(results) + "\n")


if __name__ == "__main__":
    main()
