#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test CDWUSBGadget suspend IRQ ordering and InitCoreDevice register writes."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--source', type=Path, default=here.parents[1])
args = parser.parse_args()

driver = (args.source / 'lib/usb/gadget/dwusbgadget.cpp').read_text()
pnp_start = driver.index('boolean CDWUSBGadget::UpdatePlugAndPlay (void)')
pnp_end = driver.index('\nint CDWUSBGadget::OnClassOrVendorRequest (', pnp_start)
init_start = driver.index('void CDWUSBGadget::InitCoreDevice (void)')
init_end = driver.index('\nboolean CDWUSBGadget::Reset (void)', init_start)

with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    (folder / 'pnp.inc').write_text(driver[pnp_start:pnp_end])
    (folder / 'initcoredevice.inc').write_text(driver[init_start:init_end])
    exe = folder / 'test'
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra',
                    '-Werror', '-I', tmp, str(here / 'test.cpp'), '-o', str(exe)],
                   check=True)
    subprocess.run([str(exe)], check=True)
