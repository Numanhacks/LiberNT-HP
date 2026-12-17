# HANDOFF.md: start here

This is the operational playbook for the next AI or person who opens this project on `hp-laptop`. Read this first, then `AGENTS.md`. `AGENTS.md` holds the project rules and wins over this file.

Last updated: 2026-12-17.

## The user

- Wants **short, simple replies with numbered steps**. No long explanations.
- Tests on a real **HP Laptop 14-dk1xxx** (AMD, RTL8821CE Wi-Fi), mostly via **Settings > Update** inside LiberNT (and occasionally USB ISO flash when explicitly asked).
- Builds **amd64 (x64) only**. Do not create `i386` or `arm64` build folders. Always state that in reports.

## Where things are

| What | Where |
|---|---|
| Repo (use this path!) | `C:\Users\User\Documents\LiberNT` (junction to `C:\Users\User\Documents\New folder (2)` — **never** run `cmake`/`ninja` in the path with spaces) |
| Branch | `hp-laptop` |
| Remotes | `hp` = `Numanhacks/LiberNT-HP` (push releases here); `origin` = upstream `LiberNT/LiberNT` (open PRs from a fork/branch, never push to `origin/master`) |
| Build folders | `output-Clang-amd64-release` (used for HP updates) and `output-Clang-amd64-debug` |
| Toolchain (RosBE) | `C:\Users\User\AppData\Local\RosBE\pkgs\20261015` (`cmake-3.31.6\bin`, `ninja-1.12.1`, `llvm-mingw\bin`, `llvm\bin`, `win_flex_bison-2.5.25`, `qemu-11.1.0`) |

## Pulling issues (always check both)

1. **GitHub issues & PRs**:
   - `gh issue list -R LiberNT/LiberNT --state open --limit 60 --json number,title`
   - `gh pr list -R LiberNT/LiberNT --state open --limit 30`
2. **LiberNT issue tracker** (authoritative for new user reports):
   - `https://libernt.com/w/libernt/issues/` — use the browser subagent, check both pages of Open issues, and **read all comments** (many issues have exact repro steps, logs, or are already confirmed fixed in comments).
3. Always check `origin/master` and open PRs before fixing something that may already be fixed.

## Automatic commits

- Scheduled task **"LiberNT AutoCommit"** commits and pushes to `hp/hp-laptop` every 3 minutes (`[AUTO] Snapshot <date>`).
- **Pause before edits/git work**: `schtasks /Change /TN "LiberNT AutoCommit" /DISABLE`
- **Re-enable afterwards**: `schtasks /Change /TN "LiberNT AutoCommit" /ENABLE`
- Never commit `ntos/hypervisor/amd64/amd/svm.c`, `submodules/reactos-sdk.cmake`, or `scripts/__pycache__/`.

## Building (amd64 only)

Put RosBE tools on `PATH`, set `CCACHE_DISABLE=1`, and always run from `C:\Users\User\Documents\LiberNT`:

```cmd
cd /d C:\Users\User\Documents\LiberNT
set CCACHE_DISABLE=1
set R=C:\Users\User\AppData\Local\RosBE\pkgs\20261015
set PATH=%R%\cmake-3.31.6\bin;%R%\ninja-1.12.1;%R%\llvm-mingw\bin;%R%\llvm\bin;%R%\win_flex_bison-2.5.25;%PATH%
ninja -C output-Clang-amd64-release -j6 <target>
```

- Always use **`-j6`** (higher parallelism hits "Insufficient system resources" on this PC).
- Use `liberntiso` to build `output-Clang-amd64-release\LiberNT.iso` (do **not** run `liberntimg` here — `ntfstest.img` lacks `boot/native-ntfsimg`).
- **Module gotcha**: `base/system/dwm/{dwm.c,gpud3d.cpp,backdrop.cpp,chrome.cpp,framebuttons.c,visualtree.cpp}` all compile into target **`dwmcore`** (`dwmcore.dll`), NOT `dwm` (`dwm.exe` only compiles `main.c`).
- Note: LiberNT-built Win32 `.exe` binaries return exit code `50` on the Windows 11 host; always test them inside LiberNT QEMU.

## Verifying in QEMU UEFI (headless on Windows)

Use RosBE's QEMU (`%R%\qemu-11.1.0\qemu-system-x86_64.exe`):

1. Copy a **fresh** `edk2-i386-vars.fd` every run (OVMF persists stale `Boot0006` entries otherwise).
2. Boot with:
   ```cmd
   "%R%\qemu-11.1.0\qemu-system-x86_64.exe" -machine q35,accel=whpx -cpu max -m 4096 -smp 4 ^
     -drive if=pflash,format=raw,readonly=on,file=%R%\qemu-11.1.0\share\edk2-x86_64-code.fd ^
     -drive if=pflash,format=raw,file=<scratch>\ovmf_vars.fd ^
     -cdrom C:\Users\User\Documents\LiberNT\output-Clang-amd64-release\LiberNT.iso ^
     -vga std -nic none -serial file:<scratch>\vm_serial.log ^
     -monitor tcp:127.0.0.1:4444,server,nowait -display none
   ```
3. Reaches the DWM desktop in ~80–95 seconds.
4. Connect to TCP `127.0.0.1:4444` to send `screendump <path>.ppm` (convert to PNG with PIL and view with `read_file`) and `sendkey ctrl-esc` / typed commands to test `cmd`, `pwsh`, `winget`, `tar`, `curl`, etc.
5. Note: `C_lastboot.log` collected from real HP hardware is NUL-padded (`\x00`); strip NUL bytes in Python before reading.

## Publishing an HP update (Settings > Update)

1. Pick a build number (UTC minutes since `2026-01-01T00:00:00Z`):
   `[int]((Get-Date).ToUniversalTime()-[datetime]'2026-01-01Z').TotalMinutes`
2. Stamp and build the ISO:
   ```cmd
   cmake -DLIBERNT_BUILD_NUMBER=<n> output-Clang-amd64-release
   ninja -C output-Clang-amd64-release -j6 liberntiso
   ```
3. Verify the ISO boots to desktop in QEMU.
4. Publish (always pass `--no-build --build <n>`):
   ```cmd
   python scripts\hp-update.py --no-build --build <n> --notes "<short text>"
   ```
   - Never use `--fast` delta updates when boot drivers (`ntfs.sys`) or core DLLs (`kernel32.dll`, `kernelbase.dll`) changed; always publish a full ISO.
   - Verify with `gh release list -R Numanhacks/LiberNT-HP --limit 3`.

## Current state (as of 2026-12-17)

- **PowerShell 7.7.1** (latest official release) is bundled in `Program Files\PowerShell\7` with System32 `powershell.exe`/`pwsh.exe` shims, `.NET System.Globalization.Invariant` enabled so it launches offline without full `icu.dll`, and `POWERSHELL_UPDATECHECK=Off`.
- **`winget` (`lntget`)** is on default `PATH` (`System32\winget.exe` + `LntGetAliases` + `WinGet\Links`), supports `zip`/`portable`/`msix`/`appx` + relaxed `exe`/dependency handling.
- **Inbox CLI tools**: clean-room `System32\tar.exe` (tar/tar.gz/zip) and `System32\curl.exe` (WinINet) added for `LNT-90`.
- **Kernel32/Kernelbase**: `GetStagedPackagePathByFullName` implemented and exported (`LNT-90`, unblocks OpenAI Codex CLI).
- **DWM / UxTheme**:
  - Skips CPU blur & 8-pass Gaussian shadow on `BasicRender` software rendering.
  - Fixes dropped GDI damage in `dwm.c` DX split and stale `s_dxSeen` entries.
  - Fixes custom-titlebar `- [] X` button overlap/hit-test hijacking and white left/right bars on frameless apps (OpenCode, Electron, Discord, Steam, Tauri, Rust/GPUI).
- **Hardware / USB / Brightness**: `wpdmtp` URB timeout fix (PR #3307), `hdgfx` + `monitor` brightness floor fix (PR #3306), `ConPTY` pipe leak fix (PR #3311), Developer Mode unprivileged symlinks (PR #3312).

## Open leads

1. **LNT-79 / LNT-80** — Discord Phoenix (Rust/GPUI) crash-on-launch loop; missing `Windows.Graphics.Capture` for screen share.
2. **LNT-76** — `dxgkrnl` synthesized v-blank & present queue pulsing (`present_queue_core.c`, `present.c`).
3. **LNT-74** — Explorer inline rename stripping extensions when clicking off mid-rename (`CDefView.cpp`).
4. **Boot / Safe Mode counter** — `boot.state` resets only on logon (`winlogon/sas.c`), so 2 pre-logon restarts trigger Safe Mode (`bootloader/bootmgr/main.c`); awaiting user go-ahead to reset on SCM auto-start completion and raise threshold from 2 to 3.
5. **LNT-90 remaining** — UCRT `api-ms-win-crt-*.dll` forwarders / newer `ucrtbase.dll` if needed by dynamically linked MSVC apps.

## Rules that are easy to forget

- Never use leaked Microsoft code. Never copy GPL code from Linux.
- Measure Win32 exports/behavior on this Windows 11 host (`pefile` / `ctypes`) before implementing.
- Commit author: `Numan Bashir <kemnem56@gmail.com>`. No AI attribution lines in commits; declare AI assistance in upstream `LiberNT/LiberNT` PR bodies.
- Never flash a USB stick unless the user explicitly asks for that exact action.
- Never `git stash`, `git reset --hard`, or `git clean`.
