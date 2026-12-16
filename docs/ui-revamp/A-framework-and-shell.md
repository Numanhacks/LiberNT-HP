# PROMPT A: LntUI framework + shell (taskbar, Start, tray, flyouts, notifications, desktop, Alt+Tab, DWM materials)

You are **AI-A** in a two-AI rewrite of LiberNT's whole UI to a modern Windows 11 style. **AI-B** is working at the same time on the window frame (title bar, caption buttons), the Win32 control visual styles, dialogs, Settings, File Explorer and the inbox apps.

**Before anything else, read `00-common-rules.md`** (it comes with this prompt), then `AGENTS.md` in the repo root. Every rule in them binds you. Stay strictly inside the A rows of the ownership table in section 5 of the common rules.

This is a multi-day job. Work in the milestones below, **in order**. Finish each one completely (code, tests, build, HP check) before you start the next. After each milestone, give the user one short report and one batched USB test.

---

## A-0. Survey (first 1–2 hours; write no code)

1. Read the current shell and note what exists:
   - `base/shell/explorer/`: there are several shell "styles" today (classic taskbar, `startmnu2`/`kickoff`, a Plasma-style dock and tray: `plasma*.cpp`, Earzu). Recent commits: `git log --oneline -40 -- base/shell/explorer`.
   - `dll/win32/lnttheme` (theme switching) and the apitests `modules/rostests/apitests/{explorer,lnttheme,dwmstack}`.
   - `base/system/dwm/` (the compositor), and which DWM attributes it already implements: `grep -rn DWMWA_ base/system/dwm dll/win32/dwmapi`.
   - `dll/directx/wine/dcomp`, `dll/directx/d2d1`, `dll/win32/dwrite`: what works on the HP (AMD D3D11) and what is stubbed.
     - Write a 50-line test app that builds a DComp visual tree with a D2D-drawn rounded rectangle and DirectWrite text, and animates its offset.
     - Run it on LiberNT through the stick.
     - Every missing or broken piece is a bug: fix it with its pinning test before you build on it.
2. Write `docs/ui-revamp/A-inventory.md` in your scratch directory (not the repo). For every surface you own, list:
   - its current file;
   - its Windows 11 counterpart;
   - the reference doc pages and WinUI resource keys you will use;
   - the tests that exist for it.
3. Collect Windows 11 reference screenshots at 100%, in light and dark, for every surface you own:
   - taskbar, Start, search, quick settings, calendar, notification center, toast, Alt+Tab, Task View, snap flyout, desktop context menu.
   - Ask the user to capture them on a Windows 11 PC (this dev PC runs Windows 11). Give one short list.

---

## A-1. Milestone: the LntUI framework (`dll/win32/lntui`)

A small, fast, retained-mode C++ UI framework, the LiberNT equivalent of what WinUI gives the Windows 11 shell. AI-B depends on its public header, so **freeze the public API early.** Publish `sdk/include/reactos/lnt/lntui.h` in the first working block, and change it only additively after that.

### A-1.1 Tokens (do this first)
Create `sdk/include/reactos/lnt/lntfluent.h` plus `dll/win32/lntui/tokens.cpp`:
- **Colours:** every theme brush the shell and controls need, in light, dark and high contrast:
  - `TextFillColorPrimary`/`Secondary`/`Tertiary`/`Disabled`;
  - `ControlFillColorDefault`/`Secondary`/`Tertiary`/`Disabled`;
  - `ControlStrokeColorDefault`, `CardBackgroundFillColorDefault`, `LayerFillColorDefault`, `SolidBackgroundFillColorBase`, `SubtleFillColorSecondary`/`Tertiary`;
  - `AccentFillColorDefault`/`Secondary`/`Tertiary`, `AccentTextFillColor*`, `FocusStrokeColorOuter`/`Inner`, `SystemFillColorCritical`/`Caution`/`Success`/`Attention`, `SmokeFillColorDefault`.
  - Take the exact values from WinUI's `Common_themeresources_any.xaml` (MIT) and cite it.
- **Accent:** derive it from the user's accent colour (`HKCU\Software\Microsoft\Windows\DWM\AccentColor` and `AccentColorMenu`, `HKCU\...\Explorer\Accent\AccentPalette`), in the light-1..3 and dark-1..3 shades Windows uses. Use documented keys and observed Windows 11 values only.
- **Geometry:** `ControlCornerRadius`, `OverlayCornerRadius`, window radius.
- **Spacing:** a 4 px grid.
- **Type ramp:** Caption, Body, Body Strong, Subtitle, Title, Title Large, Display, with size, line height and weight from the Typography doc.
- **Motion:** durations and easing (Fast, Normal, Slow; the "decelerate" and "point to point" curves) from the Motion doc and WinUI `ControlFastAnimationDuration` etc.
- A lookup API: `LntFluentColor(LNT_THEME, LNT_COLOR_ID)`, plus change notification when the theme or accent changes (`WM_SETTINGCHANGE` "ImmersiveColorSet", `WM_DWMCOLORIZATIONCOLORCHANGED`).
- Host test: every token resolves in all three themes; no ID is missing; the accent shade derivation matches the values observed on Windows 11.

### A-1.2 Core
- **Visual tree:** `LntElement` (base class). Each element has a parent and children, a measured and arranged rect, opacity, transform, clip, a corner radius, and hit-test visibility.
  - Elements are backed by DComp visuals: one `IDCompositionVisual` per element that needs its own layer (animation, opacity or clip); otherwise it is drawn into its parent's surface.
- **Layout:** measure/arrange, the same model as XAML:
  - `StackPanel`, `Grid` (rows and columns with auto, star and pixel sizes), `Canvas`, `WrapPanel`, `ScrollViewer` (with inertia, touchpad precision scrolling through `WM_POINTER*` and `DirectManipulation` if present, otherwise smooth wheel scrolling), and `Border` (background, border brush, corner radius, padding).
  - Layout runs only when something is marked dirty, never every frame.
- **Rendering:**
  - D2D device context on a DComp surface (`IDCompositionSurface::BeginDraw`). Redraw only dirty elements.
  - Text through DirectWrite with a text layout cache.
  - Icons through WIC from the Fluent UI System Icons assets (PNG/SVG rendered at the exact pixel size), tinted with a theme brush.
- **Materials:**
  - Acrylic: a backdrop blur plus tint plus noise, through the DWM backdrop API you add in A-5.
  - Mica: through `DWMWA_SYSTEMBACKDROP_TYPE`.
  - Inside LntUI, a `Backdrop` property on the root window maps to the DWM attribute; don't fake blur in-process.
- **Input:**
  - mouse, touch and pen through `WM_POINTER`;
  - keyboard focus with tab and arrow navigation and `FocusVisual` (two-stroke focus rect, from the tokens);
  - access keys;
  - hover, pressed and released states;
  - capture;
  - drag-and-drop helpers.
- **Animation:**
  - a composition-thread animation layer: DComp animations on visual offset, opacity and scale;
  - implicit transitions (show, hide, reposition) with Windows 11 timings;
  - a deterministic `LntClock` interface, so tests drive time;
  - respect `SPI_GETCLIENTAREAANIMATION`.
- **Threading:** one UI thread per top-level window. Assert being on the UI thread in every mutating call. No busy timers: idle means the thread blocks in `MsgWaitForMultipleObjectsEx`.
- **DPI:** per-monitor v2. All layout runs in DIPs, and the scale applies once at the root. Re-render on `WM_DPICHANGED`.
- **Accessibility:** every control implements a UIA provider (`IRawElementProviderSimple`, `IRawElementProviderFragment`) through `uiautomationcore`, with the correct ControlType, Name, states and patterns (Invoke, Toggle, Selection, Scroll, Value, ExpandCollapse).
- **Fallback:** if D3D11/DComp init fails, render the same tree to a GDI DIB through D2D's WIC bitmap target, or a minimal GDI path. Test it by forcing the fallback.

### A-1.3 Controls (the set the shell and Settings need, each matching its WinUI 3 counterpart)
- `Button`, `AccentButton`, `ToggleButton`, `HyperlinkButton`, `RepeatButton`;
- `ToggleSwitch`, `CheckBox`, `RadioButton`, `Slider`;
- `TextBox`, `PasswordBox`, `AutoSuggestBox` (Start search), `NumberBox`;
- `ComboBox`, `DropDownButton`, `SplitButton`;
- `ListView`, `GridView` (virtualized), `TreeView`;
- `ProgressBar` (determinate and indeterminate), `ProgressRing`;
- `InfoBar`, `ToolTip`, `TeachingTip`;
- `Flyout`, `MenuFlyout` (with sub-menus, separators, icons, checkmarks, keyboard accelerators), `ContentDialog`;
- `NavigationView` (left pane, used by Settings), `BreadcrumbBar`, `TabView`, `Expander`, `SettingsCard`/`SettingsExpander` (the Windows 11 Settings row);
- `CalendarView` (clock flyout), `PersonPicture`, `ImageIcon`/`FontIcon`/`BitmapIcon`.

For every control:
- **Sizes, padding, radii and colours per state** come from WinUI's `<Control>_themeresources.xaml` (cite the file).
- **Host tests:** layout sizes at 100% and 150%, the state machine (normal → pointer over → pressed → released → invoked), keyboard behaviour, and UIA properties.
- **Gallery sample:** an LntUI sample app at `modules/rostests/apitests/lntui/gallery`, which shows every control in every state. It doubles as a screenshot test source.

### A-1 is done when
- the public header is frozen;
- the gallery app runs on the HP at 60 fps in both themes;
- all host tests pass.

**Then tell the user:** "A1 done; give AI-B the go-ahead to start Settings on LntUI."

---

## A-2. Milestone: taskbar (Windows 11 layout)

**Replace** the current taskbar implementation. Following "replace, don't extend": once the new one provides every behaviour, drop the old `traywnd`/`taskswnd`/`taskband` drawing code from the build. Keep `Shell_TrayWnd`, `ITaskbarList*`, `Shell_NotifyIcon`, appbar messages and every documented API working, because apps use them.

**Layout and look:**
- 48 px tall at 100% (verify against Windows 11).
- Centered icons by default, with a left-aligned option (`HKCU\...\Explorer\Advanced\TaskbarAl`, a documented value used by Windows 11 Settings).
- The Start button, Search (icon / box / off), Task View, Widgets (hidden unless implemented).
- App buttons:
  - running indicator pills: a short grey dot for running, a long accent pill for active, an orange flash for attention (`FLASHW_*`);
  - grouping by AppUserModelID;
  - hover and pressed states;
  - right-click jump list (`ICustomDestinationList`/recent).
- Mica Alt / acrylic background, through the DWM material.
- Corner area: overflow chevron, pinned tray icons (18 px), network/volume/battery as one quick-settings button, clock and date, the notification bell or count, and the far-right "show desktop" sliver.

**Behaviour:**
- Pinning (`taskbarpin.cpp` keeps the data).
- Drag to reorder.
- Hover thumbnails: DWM live thumbnails through `DwmRegisterThumbnail`, with Windows 11 timing and hover delay.
- Middle-click opens a new instance; Shift+click opens a new instance; Ctrl+Shift+click runs as administrator.
- Keyboard: Win+T, Win+1..9, Win+B.
- Auto-hide; multi-monitor taskbars (show on all displays; show apps on the taskbar where the window is open).

**Tests (explorer apitests):**
- `Shell_TrayWnd` rect and work area (`SPI_GETWORKAREA`), and `ABM_GETTASKBARPOS`;
- button order after pin and unpin; grouping;
- the flash state;
- hit-test of each region;
- at 100% and 150% DPI.

**Performance:**
- No repaint of the whole taskbar on a clock tick; only the clock visual updates.
- Measure idle CPU and the frame time when hovering.

## A-3. Milestone: Start menu and search
- **Windows 11 Start:**
  - a centered acrylic flyout;
  - the search box at the top;
  - Pinned (a paged grid with drag reorder; pin and unpin from context menus);
  - "All apps" (an alphabetical list with letter jump-list headers);
  - Recommended (recent files and new apps);
  - user tile, power button menu (Sleep, Shut down, Restart, plus Sign out/Lock in the user tile menu).
  - Open and close animation: slide up and fade, with Windows 11 timing.
- **Data:** the existing Start menu data sources (Start Menu folders under `ProgramData` and `AppData`, pinned list storage in `startmnu*`). Keep using the documented folder locations.
- **Search:**
  - typing in Start, or Win+S, opens search;
  - results: apps first, then settings pages (from AI-B's Settings page registry), files (Windows Search if present, otherwise a fast indexed name search in the user profile), and "Run" commands;
  - keyboard: arrows, Enter, Esc, Tab between groups.
- **Tests:** open and close state, keyboard navigation order, search ranking for exact, prefix and substring matches (host test), pin persistence.

## A-4. Milestone: system tray, quick settings, calendar, notifications
- **Overflow flyout:** hidden tray icons in a grid; drag between overflow and taskbar.
- **Quick settings** (Win+A), as on Windows 11:
  - tiles for Wi-Fi, Bluetooth, Airplane mode, Battery saver, Night light, Accessibility, Nearby/Cast (only those LiberNT can back);
  - brightness and volume sliders;
  - a battery percentage line;
  - the pencil (edit) and gear (opens Settings).
  - Sub-pages: the Wi-Fi network list with connect and password entry (the user types the password), Bluetooth devices, and volume output device selection.
  - Wire them to the real backends already in the tree: `plasmanetwork`/`plasmaaudio`/`plasmabluetooth`/`plasmapower` hold the logic today. Move that logic behind clean interfaces and drop the Plasma drawing.
- **Calendar flyout** (click the clock): date header, `CalendarView` month, and focus session (only if it can be backed).
- **Notification center** (Win+N): grouped notifications, clear all, Do Not Disturb, and the media control card (`mediacontrol`).
- **Toasts:**
  - bottom-right; slide in; auto-dismiss on the documented default duration;
  - actions;
  - fed by the existing WinRT notification path (`wpnapps`, `Windows.UI.Notifications`) and `Shell_NotifyIcon` balloons (shown as toasts, as on Windows 11).
- **Tests:**
  - `Shell_NotifyIcon` add, modify and delete with `NIM_SETVERSION` 4 callbacks (existing apitests; extend them);
  - flyout placement on each taskbar edge and DPI;
  - the toast queue order;
  - DND suppresses toasts.

## A-5. Milestone: DWM materials and window corners (in `base/system/dwm`, coordinate first)
- **Attributes:** implement or verify the documented attributes:
  - `DWMWA_WINDOW_CORNER_PREFERENCE` (default, round, round-small, do-not-round);
  - `DWMWA_BORDER_COLOR`, `DWMWA_CAPTION_COLOR`, `DWMWA_TEXT_COLOR`;
  - `DWMWA_USE_IMMERSIVE_DARK_MODE`;
  - `DWMWA_SYSTEMBACKDROP_TYPE` (auto, none, Mica, Acrylic/transient, Mica Alt/tabbed);
  - `DwmExtendFrameIntoClientArea` with backdrops.
- **Rendering:**
  - rounded corners on top-level windows by default, as on Windows 11: not when maximized or snapped, and not for windows that opt out;
  - Mica: a blurred, tinted desktop wallpaper sample, static per window position;
  - Acrylic: a live backdrop blur.
  Design these as compositor passes in `gpud3d.cpp`, measured with `dwmprof` on the HP. The 60 fps budget must hold with 5 acrylic flyouts open.
- **Coordination:** another session is fixing a DWM artifact bug in `CopyOutput`/`SelectOverlays`. Don't change those functions. If you must, stop and ask the user.
- **Tests:** a dwmapi apitest for each attribute's get and set round trip, and the error codes for invalid values, matched to Windows 11. A screenshot test of corner pixels at each preference.

## A-6. Milestone: desktop, Alt+Tab, Task View, Snap
- **Desktop:**
  - wallpaper (fill, fit, stretch, tile, center, span; slideshow optional) and per-monitor wallpaper;
  - icon grid with auto-arrange and align-to-grid;
  - Windows 11 icon selection visuals;
  - a right-click menu with the Windows 11 compact menu style (LntUI `MenuFlyout`) and "Show more options" leading to the classic menu.
  - The shell32 `IContextMenu` handlers must still work.
- **Alt+Tab:** the Windows 11 overlay with live thumbnails, rounded cards, a close (X) button on hover, Alt+Shift+Tab, and Esc.
- **Task View (Win+Tab):** windows plus a virtual desktops strip, only if virtual desktops are implemented; otherwise leave a `TODO` marker and hide the strip.
- **Snap layouts:** the flyout shown when hovering the maximize button. **The hover detection is AI-B's** (window frame). AI-A provides the flyout UI and an API, `LntShowSnapLayouts(HWND, RECT buttonRect)`, plus the zone math: 2/3/4-zone layouts by screen width, as on Windows 11. Also:
  - Win+Z;
  - edge-drag snap assist with a translucent preview;
  - Win+arrow keys.
  - Host-test the zone math.

---

## Every milestone: the HP check (one trip)
Put on the stick:
1. All changed binaries.
2. `install-ui-A.cmd` and `restore-ui-A.cmd` (`PendingFileRenameOperations`).
3. `ui-check-A.cmd`, which:
   - takes `screencap` screenshots of each surface, opened through the keyboard shortcuts it sends, or by asking the user to click (short numbered steps);
   - runs `dwmprof capture 5000` while the user hovers the taskbar and opens Start;
   - copies the logs.

Then tell the user exactly what to click, in 3–6 short steps.

## Report after each milestone (short)
- What changed (files), what was dropped from the build, and the tests added with their pass counts (as read).
- The HP results: screenshots compared with Windows 11, and the frame times.
- Not checked, `INFO_NEEDED`, and "NEEDS FROM B".
- No commits unless the user asks.
