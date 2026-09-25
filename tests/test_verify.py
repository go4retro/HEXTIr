#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Compile actual drive.cpp routines with host filesystem/transport stubs.

Run: python tests/test_verify.py --out /path/to/results
Pass --baseline --source /path/to/unmodified/drive.cpp to reproduce the old bug.
This is not a full AVR, FatFs, OPEN, or electrical Hexbus test.
"""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path


def extract(source, name):
    match = re.search(r'^static [^\n]+\b' + name + r'\([^\n]*\) \{', source, re.M)
    if not match:
        raise ValueError('Missing function: ' + name)
    return source[match.start():source.index('\n}', match.end()) + 2]


def main():
    here = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=here.parent/'src/drive.cpp')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--baseline', action='store_true')
    parser.add_argument('--compiler', default='g++')
    args = parser.parse_args()
    source = args.source.read_text()
    fixture = here/'cc40_ea_beep_records.json'
    records = [bytes.fromhex(s) for s in json.loads(fixture.read_text())['records_hex']]
    vectors = ','.join('{' + ','.join(map(str, r)) + '}' for r in records)
    funcs = ['next_value_size_internal', 'next_value_size_display', 'next_value_size']
    if not args.baseline:
        funcs += ['verify_display_span']
    funcs += ['drv_verify', 'drv_read', 'drv_write']
    code = (here/'verify_harness.h').read_text() + '\n'
    code += '\n\n'.join(extract(source, f) for f in funcs)
    code += '\nstd::vector<std::vector<uint8_t>> beep={' + vectors + '};\n'
    code += (here/'verify_cases.cpp').read_text()
    args.out.mkdir(parents=True, exist_ok=True)
    cpp = args.out/'verify.cpp'
    exe = args.out/'verify.exe'
    cpp.write_text(code)
    command = [args.compiler, '-std=c++17', '-O1', '-Wall', '-Wextra',
               '-Wno-sign-compare', '-Wno-dangling-else', '-Wno-maybe-uninitialized',
               '-DBASELINE=' + str(int(args.baseline)), str(cpp), '-o', str(exe)]
    subprocess.run(command, check=True)
    result = subprocess.run([str(exe.resolve())], capture_output=True, text=True, timeout=20)
    report = {'status': 'PASS' if result.returncode == 0 else 'FAIL',
              'kind': 'baseline reproduction' if args.baseline else 'patch regression',
              'source_sha256': hashlib.sha256(args.source.read_bytes()).hexdigest(),
              'fixture_sha256': hashlib.sha256(fixture.read_bytes()).hexdigest(),
              'functions': funcs, 'observations': result.stdout.splitlines(),
              'stderr': result.stderr, 'compile_command': command,
              'limits': ['Host stubs; no real bus timing, full OPEN, or SD hardware.',
                         'Patch targets sequential DISPLAY VERIFY, not general opaque records.']}
    (args.out/'results.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report, indent=2))
    raise SystemExit(result.returncode)


if __name__ == '__main__':
    main()
