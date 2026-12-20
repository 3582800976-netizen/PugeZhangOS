#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Verify the contents of an extracted competition draft."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
manifest = json.loads((ROOT / 'MANIFEST.json').read_text())
for relative, expected in manifest['files'].items():
    path = ROOT / relative
    if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        raise SystemExit(f'Package mismatch: {relative}')
print(f"Package verified: {len(manifest['files'])} files")
