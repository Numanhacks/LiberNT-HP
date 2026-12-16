#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Task Manager lists hardware GPUs and hides the render-only software adapter
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=pathlib.Path, required=True)
parser.add_argument("--cxx", required=True)
args = parser.parse_args()
app = args.root / "base/applications/taskmgr11"
header = app / "gpu_filter.h"
if not header.exists():
    raise SystemExit("gpu_filter.h is missing: Task Manager has no adapter filter")
source = (app / "gpu.cpp").read_text()
tick = re.search(r"(?ms)^void GpuTick\(void\)\n\{.*?^\}", source)
if tick is None:
    raise SystemExit("GpuTick not found")
if "TmGpuAdapterListed" not in tick.group(0):
    raise SystemExit("GpuTick does not filter adapters through TmGpuAdapterListed")

fixture = r"""
#include <cassert>
typedef int BOOL;
typedef unsigned int UINT;
#define TRUE 1
#define FALSE 0
typedef struct { union { struct {
    UINT RenderSupported : 1; UINT DisplaySupported : 1; UINT SoftwareDevice : 1; UINT PostDevice : 1;
    UINT HybridDiscrete : 1; UINT HybridIntegrated : 1; UINT IndirectDisplayDevice : 1; UINT Reserved : 25; };
    UINT Value; }; } D3DKMT_ADAPTERTYPE;
#include "gpu_filter.h"
static D3DKMT_ADAPTERTYPE make(UINT value) { D3DKMT_ADAPTERTYPE t; t.Value = value; return t; }
int main()
{
    D3DKMT_ADAPTERTYPE amd = make(0x232b);         /* render, display, post: AMD on Windows 11 */
    D3DKMT_ADAPTERTYPE basicRender = make(0x105);  /* render, software: Microsoft Basic Render Driver on Windows 11 */
    D3DKMT_ADAPTERTYPE basicDisplay = make(0x2);   /* display only */
    D3DKMT_ADAPTERTYPE softwareDisplay = make(0x6);
    assert(TmGpuAdapterListed(&amd, TRUE));
    assert(!TmGpuAdapterListed(&basicRender, TRUE));
    assert(TmGpuAdapterListed(&basicDisplay, TRUE));
    assert(TmGpuAdapterListed(&softwareDisplay, TRUE));
    assert(TmGpuAdapterListed(&basicRender, FALSE));
    return 0;
}
"""
with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    (temp / "test.cpp").write_text(fixture)
    exe = temp / "test.exe"
    subprocess.run([args.cxx, "-std=c++17", "-I", str(app), str(temp / "test.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("taskmgr11 GPU adapter filter: OK")
