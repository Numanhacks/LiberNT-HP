# HANDOFF.md: start here

This is a note for the next AI or person who opens this project. Read it first, then `AGENTS.md`. `AGENTS.md` holds the project rules and wins over this file.

Last updated: 2026-12-16.

## The user

- Wants **short, simple replies with numbered steps**. No long explanations.
- Tests on a real **HP Laptop 14-dk1xxx** (AMD), mostly by updating from **Settings > Update** inside LiberNT.
- Builds **amd64 (x64) only**. Do not create i386 or arm64 build folders. Say that in reports.

## Where things are

| What | Where |
|---|---|
| Repo | `C:\Users\User\Documents\LiberNT` (the same folder as `C:\Users\User\Documents\New folder (2)`) |
| Branch | `hp-laptop` |
| Remotes | `hp` = the user's GitHub `Numanhacks/LiberNT-HP` (push here); `origin` = upstream `LiberNT/LiberNT` (never push) |
| Build folders | `output-Clang-amd64-release` (used for updates) and `output-Clang-amd64-debug` |
| Toolchain | RosBE at `C:\Users\User\AppData\Local\RosBE\pkgs\20261015` (llvm-mingw, llvm, cmake, ninja) |

## Automatic commits

- The scheduled task **"LiberNT AutoCommit"** commits and pushes the whole repo to `hp/hp-laptop` every 3 minutes. The commit subject is `[AUTO] Snapshot <date>`.
- The script is at `C:\Users\User\LiberNT-autocommit\autocommit.sh`, and its log is `autocommit.log` in the same folder.
- It skips a run while ninja is running, while a merge or rebase is in progress, or when the branch is not `hp-laptop`.
- It never commits `ntos/hypervisor/amd64/amd/svm.c`, `submodules/reactos-sdk.cmake` or `scripts/__pycache__/`. Leave those files alone.
- It commits other sessions' unfinished work too, so a half-done edit can break the build. That has already happened once, with Calculator.
- To pause it during risky git work: `schtasks /Change /TN "LiberNT AutoCommit" /DISABLE`, then `/ENABLE` afterwards.

## Building

Each command needs the RosBE folders on `PATH` and `CCACHE_DISABLE=1`:

```
ninja -C output-Clang-amd64-release -j6 <target>
```

- Use **`-j6`**. A full-speed build on this PC fails with "Insufficient system resources".
- Use a module name while working, or `liberntiso` for the ISO used for updates.
- Rostests are off in the release folder. Turning them on needs the user's OK.

## Publishing an update (what Settings > Update downloads)

1. Pick a build number: the minutes since 2026-01-01 UTC.
2. Run `cmake -DLIBERNT_BUILD_NUMBER=<n> output-Clang-amd64-release`.
3. Run `ninja -C output-Clang-amd64-release -j6 liberntiso`.
4. Run `python scripts\hp-update.py --no-build --build <n> --notes "<short text>"`. It pushes `HEAD` to `hp` and creates the GitHub release `b<n>` with the ISO zip and `update.json`.
   - `--fast --delta-file ...` publishes only the changed files.
5. Check the result with `gh release list --repo Numanhacks/LiberNT-HP --limit 2`.

Latest published: **build 503526** (commit `0986122`). It contains the merge below. It has not yet been tested on the laptop.

## Updating from upstream LiberNT

On 2026-12-16, 436 upstream commits were merged (merge commit `7f228e75569`) and the HP changes were kept. To do it again:

1. Make a separate worktree: `git worktree add ../LiberNT-merge -b merge-upstream hp-laptop`.
2. In it, run `git fetch origin` and `git merge origin/master`, and resolve the conflicts there.
3. Test, commit, then `git merge --ff-only merge-upstream` in the main checkout. Pause auto-commit while you do this.

Decisions from the last merge:
- **Code signing:** the CI signature code comes from upstream (`sdk/lib/ci`). The HP feature that looks for catalog files next to a driver and in its parent folder lives on in `ntos/mm/nt/ntci.c` (`MiImageInDriverCatalogs`). It is tested by `submodules/host-tests/ci/ci-whql-catalog-test.py`.
- **Host tests:** upstream rewrote many host tests in C. The HP-only Python tests (rtw8821ce, rsna, kdnet, taskmgr11, lntui, setupapi) are still registered.

## Work in progress: Windows 11-style UI revamp

The plans are in `docs/ui-revamp/`:
- `00-common-rules.md` applies to everyone.
- `A-framework-and-shell.md` is AI-A's part: framework, taskbar, Start, tray, flyouts and DWM.
- `B-frame-controls-apps.md` is AI-B's part: window frame, controls, Settings, Explorer and apps.
- `A-inventory.md` is the survey.

AI-A status:
- **A-0 survey:** done, except two things. The DComp/D2D test app has not been run on the HP yet; its files are waiting to go on the USB stick at `D:\LiberNT-Trace`. The user has not yet captured the Windows 11 reference screenshots.
- **A-1 framework:** started.
  - Done:
    - `dll/win32/lntui` (`lntui.dll`) with the Fluent tokens: colours, accent, type ramp and easing.
    - The header `sdk/include/libernt/lnt/lntfluent.h`.
    - The test `submodules/host-tests/lntui/fluent-tokens-test.py`, which passes.
  - Not built yet: the element tree, layout, input and rendering behind `sdk/include/libernt/lnt/lntui.h`. Only the header exists.
- **A-2 to A-6** (taskbar, Start, tray, DWM, desktop): not started.

Known bugs to fix:
- `base/applications/systemsettings/page_personal.cpp` `WriteAccentPalette` writes the dark shade into slot 1, but Windows 11 puts Light2 there.

## Rules that are easy to forget

- Never use leaked Microsoft code. Never copy GPL code from Linux.
- Every fix needs a test that fails before the fix and passes after it (see `AGENTS.md` > "Fixing bugs").
- No AI attribution lines in commits.
- Never flash a USB stick unless the user asks for that exact action. Batch USB tests into one trip, using plain `.cmd` files with CRLF line endings, because LiberNT has no PowerShell.
- The checkout is shared with other AI sessions. Never `git stash`, `git reset --hard` or `git clean`.
