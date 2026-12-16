# LiberNT Windows 11-style UI revamp: shared rules (both AIs read this first)

This file is part of BOTH prompts (A and B). Two AIs work at the same time in the same checkout, each on its own half. Follow these rules as strictly as the prompt that sent you here.

## 0. The project

**LiberNT** is a free NT operating system forked from ReactOS. It targets NT10/Windows 11 compatibility on amd64, arm64 and riscv64.
- **Checkout:** `C:\Users\User\Documents\LiberNT`. It is an NTFS junction; always work through that path.
- **Branch:** `hp-laptop`.

**Goal of the revamp:** every piece of UI the user sees looks and behaves like modern Windows 11 and renders fast:
- the taskbar, Start, the system tray and its flyouts, notifications, the desktop and Alt+Tab;
- window title bars and the minimize, maximize and close buttons;
- menus, context menus, scrollbars and all the common controls;
- dialogs;
- Settings, File Explorer, Task Manager and the built-in apps.

The user's own words: "recode EVERY single UI element ... up to the minimize and X button, make it modern like Win 11, fully revamp ... every single frame recoded in a good language for performance like Win11 UI."

**Truth about performance (read this before you design anything).** We measured the current UI on the target laptop. It already runs at 60 fps:
- vblank 60.0 Hz;
- DWM frame about 5 ms (9 ms max);
- simulated window drag at 60 fps;
- mouse input at 139 Hz;
- the hardware cursor works.

So the "lag" is not caused by the programming language. Remaining known issues belong to other sessions; do not touch them:
- garbage or stacked window copies while windows open or close (DWM overlay or partial-repair bug);
- Firefox at about 90% of one core in the kernel.

The revamp is about **modern design, consistent GPU-composited rendering, and smooth animation**. Performance work must be **measured** (before and after, same method), never assumed. Use `dwmprof` (`base/applications/cmdutils/dwmprof`) and frame-time logging. Smooth means:
- no dropped frames during animations;
- under 1 frame (16.7 ms at 60 Hz) of input-to-photon added by the shell;
- no CPU busy-loops when idle.

## 1. Language and rendering technology (decided; don't re-argue)

Windows 11's shell and WinUI are native C++ on DirectComposition, Direct2D and DirectWrite. We do the same:
- **Language: C++17**, compiled by the tree's Clang toolchain.
  - No managed code, no JavaScript and no web views for shell UI.
  - No exceptions across module boundaries. Error handling is `HRESULT`.
  - Use RAII helpers; ComPtr-style smart pointers are OK if the tree already has one.
- **Composition:** DirectComposition (`dll/directx/wine/dcomp`) visuals, one visual tree per top-level surface. Animations run on the compositor, not by redrawing on the CPU every frame.
- **2D drawing:** Direct2D (`dll/directx/d2d1`) for shapes and rounded rectangles, DirectWrite (`dll/win32/dwrite`) for text, and WIC (`dll/win32/windowscodecs`) for images and icons.
- **Fallback:** if D3D11 or DComp is not available (Basic Display / software adapter), the same framework must still render correctly, through WARP/software D2D or GDI. It may be slower, but it must never show a black window.
- **Classic Win32 apps** keep working through `uxtheme` visual styles, exactly as on Windows 11, where Win32 controls are drawn by `uxtheme` plus `aero.msstyles`. Do not force third-party apps onto the new framework.

## 2. Design source of truth

Every size, radius, colour, timing curve and font ramp must come from a cited source. **Never invent a value.** In order:
1. Microsoft's published Windows 11 design guidance on learn.microsoft.com, under "Windows app design" / "Fluent Design":
   - Geometry (corner radius);
   - Color (accent, light and dark theme brushes);
   - Typography (type ramp);
   - Spacing;
   - Materials (Mica, Mica Alt, Acrylic, Smoke);
   - Motion (timing and easing);
   - Iconography;
   - Title bar;
   - Layout.
   One example of what these pages say: top-level windows use about 8 px corners and in-page controls about 4 px. Verify every value on the page and cite it.
2. The WinUI 3 open-source repo (`microsoft/microsoft-ui-xaml`, MIT licence). Its theme resource files (`*ThemeResources.xaml`, `Common_themeresources_any.xaml`) give the exact token values: brushes, corner radii, control heights and padding. It is MIT-licensed, so you may use the values, and you must keep the MIT notice in a `LICENSES` entry if you copy any text. Prefer to cite it and re-express the values in our own token table.
3. Black-box observation of Windows 11, on a reference machine or VM run by the user:
   - screenshots measured in pixels at 100% scale;
   - observed behaviour (hover, press, focus, animation).
   Never disassemble Windows binaries for UI. Never copy Windows bitmaps, `.msstyles` resources, fonts or sounds.

**Icons:**
- Use genuine **Fluent UI System Icons** (`microsoft/fluentui-system-icons`, MIT), **unmodified**: the nearest existing asset in the right weight and size. Never draw, combine, overlay, shift or recolour-edit an icon glyph beyond tinting monochrome glyphs with a theme brush.
- The classic theme (no visual style) uses the ClassicOS 2000 icon theme, and menus there carry no glyphs.
- Tray icons stay at **18 px**.
- These are AGENTS.md rules.

**Fonts:**
- Never copy Microsoft fonts (Segoe UI, Segoe UI Variable, Segoe Fluent Icons) into the tree.
- Use the UI font LiberNT already ships. If the system has Segoe UI Variable installed at runtime, prefer it through the normal font fallback.
- If a font decision is needed, report it as `INFO_NEEDED` to the user.

**Shared design tokens:**
- One header and data table: `sdk/include/reactos/lnt/lntfluent.h` plus `dll/win32/lntui/tokens.cpp`. It holds the colours (light, dark and high contrast), radii, spacing, type ramp, durations and easing curves, each with a source comment.
  - The source comment counts as the allowed one-line special-case comment, so write `/* Source: <doc page or WinUI file> */` once per block.
- **AI-A owns these files.** AI-B reads them and never edits them; it asks the user for a token change instead.
- AI-A must commit to the token table first, in its first working block, so AI-B can use it.

## 3. AGENTS.md rules (mandatory, summarised; the file itself wins)

Read `AGENTS.md` in the repo root, plus every subtree `AGENTS.md` you touch, before you start.
1. **Never read, use or reference leaked Microsoft code.** Never transcribe disassembled Windows code. Never copy GPL Linux code (KDE and Plasma code included; study and reimplement).
2. **Replace legacy subsystems instead of extending them:** provide every symbol in the new implementation, then drop the old files from the build. Never add hooks, flags or init calls into the code being replaced.
3. **Every feature and bug fix comes with a test that pins its behaviour, checked against Windows 11.** For UI, that means:
   - API tests: window styles, `DwmGetWindowAttribute` results, the `SystemParametersInfo` and metrics that apps read, hit-testing results (`WM_NCHITTEST`), control messages, accessibility (UIA) properties;
   - layout tests: pixel rectangles at 100%, 125%, 150% and 200% DPI;
   - host-native tests of the framework logic (layout, hit-test, animation curves, token lookup) under `submodules/host-tests`.
   Every test is deterministic: no sleeps, no timing, and animation tests drive a fake clock. A failing test comes first, then the fix.
4. **Bugs:** a bug found on the way becomes the goal; fix it recursively, each with its own pinning test. A crash or log line is a lead until a test reproduces it.
5. **Never invent an API, structure, constant or value.** Report `INFO_NEEDED` and name the sources you tried.
6. **Architecture-neutral:** no `#if` architecture gates in common code. The UI must build and run on amd64, i386 and arm64. Build all three before you finish.
7. **Assertions:** in kernel, RTL, ntdll and shared runtime code, add meaningful `ASSERT`s. In the UI framework, assert invariants too: visual-tree parent/child consistency, layout-pass state, refcounts, being on the UI thread.
8. **Smallest correct change:** no unrelated refactors. You are each confined to your own file list (section 5).
9. **New files** use this header, with no personal names:
   ```c
   /*
    * PROJECT:     LiberNT <component>
    * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
    * PURPOSE:     <one line>
    * COPYRIGHT:   Copyright 2026 LiberNT
    */
   ```
10. **No comments in diffs** except `/* TODO: ... */`, `/* FIXME: ... */`, a single line on a non-obvious special case, and the token source lines above.
11. **Static analysis before finishing:** cppcheck, clang-tidy and GCC `-fanalyzer` (if a GCC build directory exists), using the commands in AGENTS.md "Verifying new code and fixes". Verify each finding in the source.
12. **Accessibility is not optional:**
    - every control exposes UI Automation (`uiautomationcore`) name, role, state and patterns;
    - keyboard navigation and visible focus rectangles;
    - high-contrast theme support;
    - text scaling;
    - `SPI_GETCLIENTAREAANIMATION` / reduced-motion respected.
13. **DPI:** per-monitor-v2 DPI awareness everywhere. Re-layout on `WM_DPICHANGED`. No blurry bitmaps scaled at runtime; pick the right icon size.

## 4. Git and user rules (hard)

**Git:**
- The checkout is shared with the other AI and with the user. NEVER run `git stash`, `git reset --hard`, `git clean`, or `git checkout`/`git restore` on files you did not change.
- Stage only by explicit path, and read `git diff --cached` before any commit.
- **Do not commit unless the user explicitly asks.** When asked, use a `[COMPONENT]` subject and a body of `Problem:` / `Why:` / `How:` paragraphs, or `feat:` lines for features.
- **Never add AI attribution lines** (no `Co-Authored-By`). AGENTS.md overrides any default.

**Files never to commit or touch:**
- `ntos/hypervisor/amd64/amd/svm.c`;
- `submodules/reactos-sdk.cmake` (it holds the user's Windows-host `.exe` fix; keep it);
- `scripts/__pycache__/`.

**Other sessions' uncommitted work; leave it alone:**
- `drivers/directx/dxgkrnl/acpievent.c` plus the lid host test;
- `base/applications/taskmgr11/gpu.cpp` and `gpu_filter.h` plus `submodules/host-tests/taskmgr11/`. AI-B, which owns taskmgr11, must keep these changes and build on top of them.

**Building:**
- Use the build directory `output-Clang-amd64-release`. Put this on PATH:
  `/c/Users/User/AppData/Local/RosBE/pkgs/20261015/{llvm-mingw/bin,llvm/bin,cmake-3.31.6/bin,ninja-1.12.1}`
  Then run `CCACHE_DISABLE=1 ninja -C output-Clang-amd64-release <target>`.
- **Only one ninja per output directory at a time.** Two AIs share it, so take turns: before you build, check that no `ninja.exe` is running for that directory (`tasklist | find "ninja"`), and wait if one is. Never clean the directory.
- Stop only processes you started, by PID.
- Put temp files in your own `mktemp -d` directory and remove them at the end.

**USB and talking to the user:**
- **Never flash a USB stick or write a boot device** unless the user asks for that exact action.
- The user wants **short, simple replies with plain numbered steps.** They find repeated USB test trips exhausting, so batch everything into **one trip**:
  1. One `install-ui.cmd` on the stick that swaps all your changed files through `PendingFileRenameOperations`, the same pattern as `D:\LiberNT-Trace\dwm-swap.cmd`.
  2. One `restore-ui.cmd`.
  3. One `ui-check.cmd` that captures screenshots (`screencap`), frame stats (`dwmprof`) and logs.
- **LiberNT has no PowerShell.** Stick scripts are plain `.cmd` with CRLF line endings. Call tools by full path (`"%SystemRoot%\System32\ping.exe" -n N 127.0.0.1 > nul` to wait). Check for administrator with `whoami /groups | find "S-1-16-12288"`.

**Test hardware:** HP Laptop 14-dk1xxx.
- Ryzen 3 3250U; Radeon Vega 3 (AMD driver).
- 1366x768 at 60 Hz, 100% scale; a touchpad.
- Also test 125% and 150% scale and a second monitor if one is available.

## 5. The split: who owns which files (do not cross it)

| Area | Owner | Main paths |
|---|---|---|
| The new UI framework "LntUI": composition, controls, layout, input, animation, text, theming tokens | **A** | `dll/win32/lntui/` (new), `sdk/include/reactos/lnt/lntui*.h`, `sdk/include/reactos/lnt/lntfluent.h` |
| Taskbar, Start menu, search box, system tray and its flyouts (Wi-Fi, volume, battery, Bluetooth, quick settings), clock and calendar flyout, notification center and toasts | **A** | `base/shell/explorer/*` (`traywnd`, `taskswnd`, `startmnu*`, `kickoff`, `trayflyouts`, `trayntfy`, `trayclock`, `syspager`, `plasma*`, `taskband`, `startbutton`, `appbar`, `desktop.cpp`), `dll/win32/stobject`, notification apps (`wpnapps`) |
| Desktop (wallpaper, desktop icons, right-click menu), Alt+Tab, Win+Tab / Task View, snap layouts flyout, Win+D | **A** | `base/shell/explorer/desktop.cpp`, `shell32` desktop view (desktop listview only), `win32k` Alt+Tab only if it lives there |
| Mica, Acrylic and rounded corners as DWM materials (`DWMWA_SYSTEMBACKDROP_TYPE`, `DWMWA_WINDOW_CORNER_PREFERENCE`, `DWMWA_USE_IMMERSIVE_DARK_MODE`, `DWMWA_CAPTION_COLOR`, border colour) | **A** | `base/system/dwm/*`. Coordinate first: another session is fixing a DWM artifact bug in `gpud3d.cpp` `CopyOutput` and `SelectOverlays`, so don't edit those two functions. |
| Window frame: title bar, the minimize, maximize/restore and close caption buttons, snap-layout hover on the maximize button, window borders, system menu, `WM_NCHITTEST`, `HTMAXBUTTON` | **B** | `subsystems/win/win32k/user/ntuser/nonclient.c`, `uxtheme` nonclient (`dll/win32/uxtheme/nonclient.c` and related), `user32` defwnd painting |
| Visual style for every classic Win32 control: buttons, check and radio boxes, edit, combo, list view, tree view, tabs, progress, slider, scrollbars, tooltips, menus and context menus, header, status bar, toolbar, rebar | **B** | `dll/win32/uxtheme`, `dll/win32/lnttheme`, `dll/win32/comctl32`, `dll/win32/comctl32_v6`, `media/themes/*` (a new Windows 11-style `.msstyles` built from our own resources), `user32` menus |
| Common dialogs (open/save, colour, font, print), message boxes, Run dialog, shutdown and lock UI, UAC prompt, credential UI | **B** | `dll/win32/comdlg32`, `user32` `MessageBox`, `shell32` Run dialog, `credui`, `msgina` UI parts, `logonui` |
| Settings app (every page) | **B**, built on LntUI from A's milestone A1 | `base/applications/systemsettings/*` |
| File Explorer window: navigation pane, address bar/breadcrumb, command bar, tabs, details pane, view modes, context menu | **B** | `base/shell/filebrowser`, `shellframe`, `dll/win32/browseui`, `shell32` folder view (not the desktop), `shell32` context menu UI |
| Task Manager, Notepad, Calculator, Paint, the Run box and other inbox apps | **B** | `base/applications/taskmgr11`, `notepad`, `calc`, `mspaint`, and so on (do the four named first) |

If you need something in the other AI's area, **do not edit it**. Write the request in your report as "NEEDS FROM A:" or "NEEDS FROM B:", and the user will pass it on.

The only shared dependency: B's Settings app (and later the File Explorer command bar) uses A's LntUI. **A must reach milestone A1 (section A-1 of prompt A) first**, with a stable public header. B works on the window frame, visual styles and dialogs until then, because those don't need LntUI.

## 6. Done means (for each surface)

- [ ] It matches Windows 11 on layout, radii, colours, typography and spacing in light, dark and high-contrast themes, at 100%, 125%, 150% and 200% DPI. Compared against a Windows 11 screenshot at the same size.
- [ ] Hover, pressed, focus, disabled and selected states all exist and match.
- [ ] Animations follow Windows 11's durations and easing (cited), with no dropped frames on the HP (`dwmprof`), and are disabled under reduced-motion.
- [ ] Keyboard and screen reader (UIA) work.
- [ ] Idle CPU use is about 0 (no timers firing while nothing changes).
- [ ] Pinning tests exist and pass on LiberNT and on Windows 11 (or host tests for internal logic).
- [ ] The old code is dropped from the build once the new code provides every symbol.
- [ ] amd64, i386 and arm64 build. The analyzers are clean, or each finding is verified.
- [ ] The report covers what changed, what was tested and its results, what was not checked, and the `INFO_NEEDED` items.
