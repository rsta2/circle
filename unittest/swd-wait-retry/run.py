#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test CSWDLoader ADIv5 ORUNDETECT and DP_WAIT retry handling with the driver source."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path, default=here.parents[1])
args = parser.parse_args()

driver = (args.source / 'addon/pico/swdloader.cpp').read_text()
start = driver.index('void CSWDLoader::ClearOverrun (void)')
end = driver.index('\nvoid CSWDLoader::SelectTarget (', start)

prefixes = ('TURN_', 'SWD_', 'WR_DP_', 'RD_DP_', 'DP_', 'WR_AP_', 'RD_AP_')
defines = [line for line in driver.splitlines()
           if line.lstrip().startswith('#define ')
           and line.lstrip().split()[1].startswith(prefixes)]

with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    (folder / 'swd_defs.inc').write_text('\n'.join(defines))
    (folder / 'swd_ops.inc').write_text(driver[start:end])
    exe = folder / 'test'
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra',
                    '-Werror', '-I', tmp, str(here / 'test.cpp'), '-o', str(exe)],
                   check=True)
    subprocess.run([str(exe)], check=True)
