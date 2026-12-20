#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Package the draft only after recorded local checks match the current source."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    report = json.loads((ROOT / 'evidence/summary.json').read_text())
    if report.get('status') != 'PASS' or not report.get('tested_sources'):
        raise SystemExit('Run make check successfully before packaging.')
    current = {str(path.relative_to(ROOT)) for path in ROOT.rglob('*')
               if path.is_file() and '__pycache__' not in path.parts and path.suffix != '.pyc'
               and (path.relative_to(ROOT).parts[0] in ('kernel', 'user', 'linker', 'tools', 'tests', 'scripts')
                    or str(path.relative_to(ROOT)) in ('Makefile', 'common.mk'))}
    if current != set(report['tested_sources']):
        raise SystemExit('Source files added or removed since testing. Run make check again.')
    for name, digest in report['tested_sources'].items():
        if hashlib.sha256((ROOT / name).read_bytes()).hexdigest() != digest:
            raise SystemExit(f'Changed after testing: {name}. Run make check again.')
    result = subprocess.run(['make', '--no-print-directory', '-j4', 'PLATFORM=qemu', 'PROFILE=course', 'STORAGE=virtio', 'CPUNUM=2', 'all'], cwd=ROOT, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(result.stdout + result.stderr)
    artifacts = ROOT / 'artifacts'
    artifacts.mkdir(exist_ok=True)
    variants = [(['PLATFORM=qemu', 'PROFILE=linux-smoke', 'STORAGE=ram', 'CPUNUM=2'],
                 'target/qemu-ram-linux/kernel/kernel-qemu.elf', 'linux-smoke.elf'),
                (['PLATFORM=vf2', 'PROFILE=course', 'STORAGE=ram'], 'target/vf2/kernel/kernel-vf2.bin', 'kernel-vf2.bin')]
    for arguments, source, dest in variants:
        command = ['make', '--no-print-directory', '-j4', *arguments]
        result = subprocess.run(command, cwd=ROOT, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            raise SystemExit(result.stdout)
        shutil.copy2(ROOT / source, artifacts / dest)
    shutil.copy2(ROOT / 'kernel-rv', artifacts / 'kernel-rv')
    paths = []
    for path in sorted(ROOT.rglob('*')):
        relative = path.relative_to(ROOT)
        if (not path.is_file() or path.is_symlink() or
                relative.parts[0] in ('target', 'dist', '.git') or
                '__pycache__' in relative.parts or str(relative) == 'MANIFEST.json'):
            continue
        paths.append((path, relative))
    manifest = {'format': 'PugeZhangOS East China regional draft v0.2',
                'official_submission_ready': False,
                'files': {str(rel): hashlib.sha256(path.read_bytes()).hexdigest()
                          for path, rel in paths}}
    manifest_path = ROOT / 'MANIFEST.json'
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + '\n')
    dist = ROOT / 'dist'
    dist.mkdir(exist_ok=True)
    output = dist / 'PugeZhangOScomp-v0.2-east-draft.tar.gz'
    with tarfile.open(output, 'w:gz') as archive:
        for path, relative in paths + [(manifest_path, Path('MANIFEST.json'))]:
            archive.add(path, arcname='PugeZhangOScomp/' + str(relative))
    digest = hashlib.sha256(output.read_bytes()).hexdigest()
    (dist / (output.name + '.sha256')).write_text(f'{digest}  {output.name}\n')
    print(output)
    print(digest)


if __name__ == '__main__':
    main()
