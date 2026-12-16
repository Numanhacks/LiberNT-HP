#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify ucrtbase.dll allocator exports are safe for runtime jump patching
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import struct
import sys

ALLOCATOR_EXPORTS = (
    "_malloc_base",
    "_calloc_base",
    "_realloc_base",
    "_free_base",
    "malloc",
    "calloc",
    "realloc",
    "free",
    "_msize",
    "_expand",
    "_recalloc",
    "_aligned_malloc",
    "_aligned_free",
    "_aligned_realloc",
    "_aligned_recalloc",
    "_aligned_msize",
    "_aligned_offset_malloc",
    "_aligned_offset_realloc",
    "_aligned_offset_recalloc",
)

PATCH_BASE = 0x00007FFB171D0000
INLINE_JUMP_SIZE = 14
PRE_SLOT_SIZE = 8
SHORT_JUMP_SIZE = 6
PADDING_BYTES = (0xCC, 0x90)


def parse_pe(data):
    if data[:2] != b"MZ":
        raise ValueError("Not a PE file (missing MZ header)")
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
        raise ValueError("Not a PE file (missing PE signature)")
    machine, num_sections = struct.unpack_from("<HH", data, e_lfanew + 4)
    if machine != 0x8664:
        raise ValueError(f"Expected AMD64 PE (0x8664), got 0x{machine:04x}")
    opt_size = struct.unpack_from("<H", data, e_lfanew + 20)[0]
    opt_off = e_lfanew + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic != 0x20B:
        raise ValueError(f"Expected PE32+ (0x20b), got 0x{magic:04x}")

    export_rva, export_size = struct.unpack_from("<II", data, opt_off + 112)
    sec_off = opt_off + opt_size
    sections = []
    for i in range(num_sections):
        off = sec_off + i * 40
        name = data[off:off + 8].rstrip(b"\0").decode("latin1")
        vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", data, off + 8)
        sections.append((name, vaddr, vsize, rptr, rsize))

    def rva_to_raw(rva):
        for _, vaddr, vsize, rptr, rsize in sections:
            span = max(vsize, rsize)
            if vaddr <= rva < vaddr + span:
                raw = rptr + (rva - vaddr)
                if raw < rptr + rsize:
                    return raw
        return None

    exports = {}
    if export_rva:
        exp_raw = rva_to_raw(export_rva)
        num_funcs, num_names, funcs_rva, names_rva, ords_rva = struct.unpack_from(
            "<IIIII", data, exp_raw + 20
        )
        funcs_raw = rva_to_raw(funcs_rva)
        names_raw = rva_to_raw(names_rva)
        ords_raw = rva_to_raw(ords_rva)
        for i in range(num_names):
            name_rva = struct.unpack_from("<I", data, names_raw + i * 4)[0]
            name_raw = rva_to_raw(name_rva)
            end = data.index(b"\0", name_raw)
            name = data[name_raw:end].decode("ascii", errors="replace")
            ordinal = struct.unpack_from("<H", data, ords_raw + i * 2)[0]
            if ordinal < num_funcs:
                func_rva = struct.unpack_from("<I", data, funcs_raw + ordinal * 4)[0]
                if not (export_rva <= func_rva < export_rva + export_size):
                    exports[name] = func_rva

    return sections, rva_to_raw, exports


def simulate_patch_order(data, rva_to_raw, exports, order):
    image = bytearray(data)
    expected = {}
    errors = []

    for idx, name in enumerate(order):
        rva = exports[name]
        raw = rva_to_raw(rva)
        target = PATCH_BASE + ((idx + 1) << 4)
        expected[name] = (rva, raw, target)

        pre_ok = raw >= PRE_SLOT_SIZE and all(
            b in PADDING_BYTES for b in image[raw - PRE_SLOT_SIZE:raw]
        )
        if pre_ok:
            struct.pack_into("<Q", image, raw - PRE_SLOT_SIZE, target)
            # jmp qword ptr [rip - 14] (reads [raw - 8])
            image[raw:raw + SHORT_JUMP_SIZE] = b"\xFF\x25" + struct.pack("<i", -14)
        else:
            # jmp qword ptr [rip + 0]; dq target
            image[raw:raw + SHORT_JUMP_SIZE] = b"\xFF\x25\x00\x00\x00\x00"
            struct.pack_into("<Q", image, raw + SHORT_JUMP_SIZE, target)

    for name, (rva, raw, want) in expected.items():
        if image[raw:raw + 2] != b"\xFF\x25":
            errors.append(
                f"{name} (RVA 0x{rva:x}): opcode corrupted ({image[raw:raw + 2].hex()})"
            )
            continue
        disp = struct.unpack_from("<i", image, raw + 2)[0]
        slot_raw = raw + SHORT_JUMP_SIZE + disp
        got = struct.unpack_from("<Q", image, slot_raw)[0]
        if got != want:
            errors.append(
                f"{name} (RVA 0x{rva:x}): jump target corrupted: got 0x{got:016x}, expected 0x{want:016x}"
            )

    return errors


def check_dll(path):
    with open(path, "rb") as f:
        data = f.read()

    _, rva_to_raw, exports = parse_pe(data)
    missing = [name for name in ALLOCATOR_EXPORTS if name not in exports]
    if missing:
        print(f"FAIL: missing allocator exports: {', '.join(missing)}", file=sys.stderr)
        return 1

    all_export_rvas = sorted(set(exports.values()))
    errors = []

    for name in ALLOCATOR_EXPORTS:
        rva = exports[name]
        raw = rva_to_raw(rva)
        if raw is None:
            errors.append(f"{name}: RVA 0x{rva:x} not mapped in any section")
            continue
        nxt = next((r for r in all_export_rvas if r > rva), None)
        if nxt is not None and (nxt - rva) < INLINE_JUMP_SIZE:
            errors.append(
                f"{name} (RVA 0x{rva:x}): only {nxt - rva} bytes before next export at 0x{nxt:x}"
            )

    # Check both base-first and public-first patch orders.
    errors.extend(simulate_patch_order(data, rva_to_raw, exports, ALLOCATOR_EXPORTS))
    errors.extend(simulate_patch_order(data, rva_to_raw, exports, tuple(reversed(ALLOCATOR_EXPORTS))))

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1

    print(f"PASS: {path} ({len(ALLOCATOR_EXPORTS)} allocator exports patch-safe)")
    return 0


def main():
    parser = argparse.ArgumentParser(description="Verify ucrtbase allocator export patch safety")
    parser.add_argument("--dll", required=True, help="Path to ucrtbase.dll")
    args = parser.parse_args()
    return check_dll(args.dll)


if __name__ == "__main__":
    sys.exit(main())
