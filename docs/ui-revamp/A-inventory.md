# AI-A inventory (A-0 survey, 2026-12-16)

Repo: `C:\Users\User\Documents\LiberNT`, branch `hp-laptop`. No code changed in the tree for A-0.

## Design references used for every surface
- Geometry: https://learn.microsoft.com/windows/apps/design/style/rounded-corner
- Color: https://learn.microsoft.com/windows/apps/design/style/color
- Typography: https://learn.microsoft.com/windows/apps/design/style/typography
- Spacing: https://learn.microsoft.com/windows/apps/design/style/spacing
- Materials: https://learn.microsoft.com/windows/apps/design/style/mica , .../acrylic
- Motion: https://learn.microsoft.com/windows/apps/design/motion/timing-and-easing
- Iconography: https://learn.microsoft.com/windows/apps/design/style/iconography/overview
- WinUI 3 (MIT): `microsoft-ui-xaml` `src/controls/dev/CommonStyles/Common_themeresources_any.xaml`
  and the per-control `*_themeresources.xaml`.

## Surfaces

| Surface | Current file(s) | Win 11 counterpart | WinUI keys / doc | Existing tests |
|---|---|---|---|---|
| Taskbar | `base/shell/explorer/traywnd.cpp` (6835 lines), `taskswnd.cpp` (5360), `taskband.cpp`, `tbsite.cpp`, `taskicon.cpp`, `taskbarpin.cpp` (pin data), `appbar.cpp` | Windows 11 taskbar, 48 px, centred | `TaskbarItem*` not in WinUI; use `SubtleFillColor*`, `AccentFillColorDefault`, `ControlCornerRadius` | explorer apitests: `TaskbarGrouping`, `ExplorerPin`, `TaskPreview`, `TaskIconScale`, `TaskIconWait`, `SecondaryTaskbars`, `RoundShapes`, `DockRunningDots`; host `explorer/tray-endsession-test.py` |
| Start button | `startbutton.cpp` | Start glyph button | Fluent "Start" is a Windows logo: INFO_NEEDED (no Fluent System Icon; logo is a trademark) | `StartButton.c` |
| Start menu | `startmnu2.cpp` (4789), `startmnu.cpp`, `startmnucust.cpp`, `startmnusite.cpp`, `startctxmnu.cpp`, `kickoff.cpp` (Plasma) | Win 11 Start flyout | `OverlayCornerRadius`, `AcrylicInAppFillColorDefault`, `GridViewItem*`, `AutoSuggestBox*` | `StartSearchCommand.c`; lnttheme `options.c` |
| Search | inside `startmnu2.cpp` | Start search / Win+S | `AutoSuggestBox_themeresources.xaml` | `StartSearchCommand.c` |
| Tray / overflow | `trayntfy.cpp`, `syspager.cpp` (2587), `notifyiconscust.cpp`, `plasmatray.cpp` | Notification area + overflow flyout | `Flyout*`, 18 px icons (AGENTS.md) | `TrayChevron.c`, `TrayPanelFullScreen.c` |
| Quick settings | `trayflyouts.cpp` (15176), `plasmanetwork.cpp`, `plasmaaudio.cpp`, `plasmabluetooth.cpp`, `plasmapower.cpp`; `dll/shellext/stobject` | Quick settings (Win+A) | `ToggleButton*`, `Slider*` | `VolumeOsd.c` |
| Clock / calendar | `trayclock.cpp` (1173), `plasmaclock.cpp` (1005) | Calendar flyout | `CalendarView_themeresources.xaml` | `SecondaryClockPanel.c` |
| Notifications / toasts | `plasmanotify.cpp`, `plasmatoast.cpp`, `plasmamedia.cpp`, `dll/win32/wpnapps` | Notification center (Win+N), toasts | `InfoBar*`, `TeachingTip*` | none specific |
| Show desktop | `traydeskbtn.cpp` | far-right sliver | — | `ShowDesktopHotkey.c` |
| Desktop | `desktop.cpp` (207), shell32 desktop view | Desktop, compact context menu | `MenuFlyout_themeresources.xaml` | none specific |
| Alt+Tab | `subsystems/win/win32k/user/user32/controls/appswitch.c` (895) | Alt+Tab overlay | `OverlayCornerRadius` | none found |
| Snap zones | `sdk/include/libernt/winsnap.h` (win32k zone math, FIXME on corner threshold), hover in `dll/win32/uxtheme/nonclient.c` (B) | Snap layouts flyout | — | win32k host tests |
| DWM materials/corners | `base/system/dwm/{backdrop.cpp,material.h,kawase.h,chrome.cpp,gpud3d.cpp}`; attrs stored by `dll/win32/dwmapi/dwmapi_main.c` as `LiberNT.Dwm.*` props; read by `win32k/user/ntuser/composition.c` (corner pref, backdrop type) and `menu.c` (menus already use the transient backdrop) | DWM Mica/Acrylic/corners | `DWMWA_*` docs | `dwmstack` apitests (`composition_effects.c`, `glass_*`, `rim_light.c`...); `dcomp` apitests |

## Graphics stack status (source read)
- DComp: `dll/directx/wine/dcomp/device.c` (3218 lines), over NtDComposition channels. `CreateVirtualSurface` and a few modern-device methods return `E_NOTIMPL`. `BeginDraw` with `IID_ID2D1DeviceContext` is implemented.
  Lead: `BeginDraw` waits on the release event with a 5000 ms timeout and ignores the result (`device.c` ~1461).
- D2D: `dll/directx/d2d1` (85 `E_NOTIMPL` sites); DWrite: `dll/win32/dwrite` (22 `E_NOTIMPL` sites). Apitests exist for both.
- Probe app (`scratchpad/probe/dcompprobe.cpp`): Windows 11 here = 0 failures on hardware and WARP. LiberNT HP run pending (stick).

## Facts that change the plan
- `sdk/include/reactos/` does not exist; LiberNT's private headers live in `sdk/include/libernt/` (e.g. `lnttheme.h`). Reading I proceed on: tokens and LntUI headers go to `sdk/include/libernt/lnt/lntfluent.h` and `.../lnt/lntui.h`, included as `<lnt/lntui.h>`.
- Rostests are not enabled in either build directory (`ENABLE_ROSTESTS=FALSE`). Apitests can't be built without reconfiguring the shared output directory: needs the user's OK.
- Only `output-Clang-amd64-{debug,release}` exist; i386 and arm64 build directories do not. Creating them needs `configure.sh` (user OK, disk/time).
- UI font: `Segoe UI` -> `Selawik` via FontSubstitutes (`image/data/hivesft.inf:1173`). Selawik has Light/Semilight/Semibold/Bold, enough for the type ramp.
- Fluent UI System Icons are already vendored for tray/status icons (`media/graphics/tray-icons/fluent`, revision 4d685f77).
