#!/usr/bin/env python3
"""Record isolated local regressions. Results are not official contest scores."""
import hashlib
import contextlib
import json
import os
from pathlib import Path
import runpy
import shutil
import signal
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
EVIDENCE = ROOT / 'evidence'


def record_build(work, name, arguments):
    result = subprocess.run(['make', '--no-print-directory', '-j4', *arguments],
                            cwd=work, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=90)
    (EVIDENCE / f'{name}.log').write_text(result.stdout)
    if result.returncode:
        raise RuntimeError(f'{name} build failed, see evidence/{name}.log')


def linux_probe(work, cpus):
    name = f'linux-smoke-cpu{cpus}'
    record_build(work, name + '-build',
                 ['PROFILE=linux-smoke', 'STORAGE=ram', f'CPUNUM={cpus}'])
    argv = ['qemu-system-riscv64', '-machine', 'virt', '-bios', 'default',
            '-kernel', 'target/qemu-ram-linux/kernel/kernel-qemu.elf',
            '-m', '130M', '-smp', str(cpus), '-nographic']
    process = subprocess.Popen(argv, cwd=work, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               start_new_session=True)
    try:
        output, _ = process.communicate(timeout=3)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGTERM)
        output, _ = process.communicate(timeout=5)
    log = output.decode(errors='replace').replace('\r', '')
    (EVIDENCE / f'{name}.log').write_text(log)
    required = ['[linux-probe] PASS', '[linux-abi] exit status=0',
                'nr=0x000000007fffffff', '[linux-probe] dup-write', '[linux-probe] stderr']
    if log.count('[linux-abi] unsupported') != 1 or 'ERROR: ' in log or not all(text in log for text in required) or 'FAIL' in log or 'panic!' in log:
        raise RuntimeError(f'{name} failed')
    return name


def main():
    EVIDENCE.mkdir(exist_ok=True)
    report = {'kind': 'local-regression', 'official_score': None, 'results': [],
              'started_utc': time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())}
    report['tested_sources'] = {}
    for path in sorted(ROOT.rglob('*')):
        relative = path.relative_to(ROOT)
        if path.is_file() and (relative.parts[0] in ('kernel', 'user', 'linker', 'tools', 'tests', 'scripts') or str(relative) in ('Makefile', 'common.mk', 'scripts/package.py')) and path.suffix != '.pyc':
            report['tested_sources'][str(relative)] = hashlib.sha256(path.read_bytes()).hexdigest()
    suite = runpy.run_path(str(ROOT / 'tests/course_regression.py'))
    try:
        for storage in ('virtio', 'ram'):
            with tempfile.TemporaryDirectory(prefix=f'pgos-comp-{storage}-') as directory:
                work = Path(directory) / 'source'
                shutil.copytree(ROOT, work, ignore=shutil.ignore_patterns(
                    'target', 'dist', 'evidence', '.git', 'kernel-rv'))
                with contextlib.ExitStack() as stack:
                    old = {key: os.environ.get(key) for key in ('STORAGE', 'PROFILE')}
                    def restore():
                        for key, value in old.items():
                            if value is None:
                                os.environ.pop(key, None)
                            else:
                                os.environ[key] = value
                    stack.callback(restore)
                    os.environ.update(STORAGE=storage, PROFILE='course')
                    for case, cpus in [('test_1', 1), ('test_1', 2), ('test_2', 2),
                                       ('test_3', 2), ('test_4', 2),
                                       ('test_extra_io', 2), ('test_extra_mem', 2), ('test_extra_diag', 2),
                                       ('demo', 1), ('demo', 2), ('shell', 2)]:
                        label = f'{storage}-{case}-cpu{cpus}'
                        raw = suite['boot'](work, Path(directory) / f'{case}.img',
                                            case, cpus, suite['inputs'](case))
                        (EVIDENCE / f'{label}.log').write_text(raw.replace('\0', ''))
                        suite['check'](case, cpus, raw)
                        report['results'].append({'case': label, 'status': 'PASS'})
                        print(label + ' PASS', flush=True)
                    name = 'shell-remount' if storage == 'virtio' else 'ram-reboot'
                    dialogue = suite['inputs'](name) if storage == 'virtio' else [
                        (suite['PROMPT'], b'ls /'), (suite['PROMPT'], b'exit')]
                    raw = suite['boot'](work, Path(directory) / 'shell.img',
                                        'shell', 2, dialogue)
                    (EVIDENCE / f'{storage}-{name}.log').write_text(raw.replace('\0', ''))
                    if storage == 'virtio':
                        suite['check'](name, 2, raw)
                    elif suite['DONE'].decode() not in raw or 'workdir' in raw or 'ABC.txt' in raw:
                        raise RuntimeError('RAM reboot failed to restore initial image')
                    report['results'].append({'case': storage + '-' + name, 'status': 'PASS'})
                    print(storage + '-' + name + ' PASS', flush=True)
                if storage == 'ram':
                    for cpus in (1, 2):
                        name = linux_probe(work, cpus)
                        report['results'].append({'case': name, 'status': 'PASS'})
                        print(name + ' PASS', flush=True)
                    record_build(work, 'vf2-build', ['PLATFORM=vf2', 'PROFILE=course', 'all'])
                    report['results'].append({'case': 'vf2-cross-build', 'status': 'PASS'})
        report['status'] = 'PASS'
    except Exception as error:
        report.update(status='FAIL', error=str(error))
        raise
    finally:
        report['finished_utc'] = time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())
        report['environment'] = {}
        for command in (['riscv64-linux-gnu-gcc', '--version'], ['qemu-system-riscv64', '--version']):
            result = subprocess.run(command, capture_output=True, text=True)
            report['environment'][command[0]] = result.stdout.splitlines()[0]
        (EVIDENCE / 'summary.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    print('Local checks PASS. Official tests remain unverified.')


if __name__ == '__main__':
    main()
