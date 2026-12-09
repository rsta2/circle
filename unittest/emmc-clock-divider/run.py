#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import pathlib
import subprocess
import tempfile

here = pathlib.Path(__file__).resolve().parent
src = (here / '../../addon/SDCard/emmc.cpp').read_text()


def extract_fn(text, sig):
    start = text.index(sig)
    i = text.index('{', start)
    depth = 0
    while i < len(text):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        i += 1
    raise RuntimeError(f'unterminated function: {sig}')


sigs = [
    'u32 CEMMCDevice::GetClockDivider (u32 base_clock, u32 target_rate)',
    'int CEMMCDevice::SwitchClockRate (u32 base_clock, u32 target_rate)',
    'int CEMMCDevice::TimeoutWait (unsigned long reg, unsigned mask, int value, unsigned usec)',
]

with tempfile.TemporaryDirectory() as tmp:
    extracted = '\n\n'.join(extract_fn(src, s) for s in sigs) + '\n'
    (pathlib.Path(tmp) / 'emmc_extracted.inc').write_text(extracted)
    exe = pathlib.Path(tmp) / 'test'
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra',
                    '-Werror', '-I', tmp, str(here / 'test.cpp'), '-o', str(exe)],
                   check=True)
    subprocess.run([str(exe)], check=True)
