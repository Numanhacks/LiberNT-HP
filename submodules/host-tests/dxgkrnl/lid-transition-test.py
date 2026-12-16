#!/usr/bin/env python3
# PROJECT: LiberNT host-native tests
# LICENSE: GPL-3.0-or-later
# PURPOSE: Exercise lid snapshots and transitions through the power callback
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=pathlib.Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/directx/dxgkrnl/acpievent.c").read_text()
callback = re.search(r"(?ms)^static NTSTATUS\nNTAPI\nDxgkpLidSwitchCallback\(.*?^}", source)
if callback is None:
    raise RuntimeError("DxgkpLidSwitchCallback not found")

fixture = r"""
#include <assert.h>
#include <stdint.h>

typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef const void *LPCGUID;
typedef void *PVOID;
typedef struct {
    struct { LONG LastLidState; } AcpiEvents;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;

#define NTAPI
#define _In_
#define _In_reads_bytes_(n)
#define _Inout_opt_
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define STATUS_SUCCESS 0
#define TRUE 1
#define DxgkPowerStateEvent 2
#define PO_CB_LID_SWITCH_STATE 4
#define DXGKRNL_WARN(...) ((void)0)
#define DXGKRNL_TRACE(...) ((void)0)
#define ASSERT assert

static LONG InterlockedExchange(LONG *slot, LONG state)
{
    LONG previous = *slot;
    *slot = state;
    return previous;
}

static unsigned count;
static ULONG arguments[4];

static void DxgkpQueueAcpiEvent(PDXGKRNL_ADAPTER adapter, int type, ULONG code,
                                int hasArgument, ULONG argument)
{
    assert(adapter != NULL);
    assert(type == DxgkPowerStateEvent);
    assert(code == PO_CB_LID_SWITCH_STATE);
    assert(hasArgument);
    assert(count < sizeof(arguments) / sizeof(arguments[0]));
    arguments[count++] = argument;
}
"""

checks = r"""
static void report(PDXGKRNL_ADAPTER adapter, ULONG state)
{
    assert(DxgkpLidSwitchCallback(NULL, &state, sizeof(state), adapter) == STATUS_SUCCESS);
}

int main(void)
{
    DXGKRNL_ADAPTER adapter;

    for (ULONG initial = 0; initial <= 1; ++initial)
    {
        adapter.AcpiEvents.LastLidState = -1;
        count = 0;

        report(&adapter, initial);
        assert(count == 0 && "the initial snapshot is not a lid transition");
        report(&adapter, initial);
        assert(count == 0 && "a replay is not a lid transition");
        report(&adapter, 1 - initial);
        assert(count == 1 && arguments[0] == 1 - initial && "first real transition");
        report(&adapter, 1 - initial);
        assert(count == 1 && "duplicate transition");
        report(&adapter, initial);
        assert(count == 2 && arguments[1] == initial && "reverse transition");
        report(&adapter, 2);
        assert(adapter.AcpiEvents.LastLidState == (LONG)initial && count == 2);
    }
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / "test.c"
    binary = pathlib.Path(temp) / "test.exe"
    path.write_text(fixture + callback.group() + checks)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wno-unused-function",
                    "-o", str(binary), str(path)], check=True)
    subprocess.run([str(binary)], check=True)
