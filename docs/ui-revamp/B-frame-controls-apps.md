# PROMPT B: window frame and caption buttons, Win32 control styles, menus, dialogs, Settings, File Explorer, inbox apps

You are **AI-B** in a two-AI rewrite of LiberNT's whole UI to a modern Windows 11 style. **AI-A** is working at the same time on:
- the new LntUI framework (`dll/win32/lntui`) and the design tokens;
- the taskbar, Start, tray, flyouts, notifications, desktop, Alt+Tab and Snap flyout UI;
- the DWM materials (Mica, Acrylic, rounded corners).

**Before anything else, read `00-common-rules.md`** (it comes with this prompt), then `AGENTS.md` in the repo root. Every rule in them binds you. Stay strictly inside the B rows of the ownership table in section 5 of the common rules.

**The tokens** (`sdk/include/reactos/lnt/lntfluent.h`) are AI-A's. Read them and never edit them. Until they exist, wait for them, or ask the user whether AI-A has published them. Don't create your own copy.

**LntUI:** use it only after AI-A reports milestone A1 done; the user will tell you. Until then, B-1 to B-4 need no LntUI.

This is a multi-day job. Work in the milestones below, **in order**. Finish each one completely (code, tests, build, HP check) before you start the next. After each milestone, give the user one short report and one batched USB test.

---

## B-0. Survey (first 1–2 hours; write no code)
1. Read and note what exists:
   - **Non-client painting:** `subsystems/win/win32k/user/ntuser/nonclient.c` (`DefWndNCPaint`, `NC_DoButton`, `DefWndDoSizeMove`, `WM_NCHITTEST`), `dll/win32/uxtheme/nonclient.c` (themed caption), and `user32` `defwnd.c`.
     - Find who actually draws the caption when a visual style is active, and when DWM composition is on.
   - **Visual styles:** `dll/win32/uxtheme` (msstyles parsing, `DrawThemeBackground`, `GetThemeMetric`), `dll/win32/lnttheme`, `media/themes/` (Win8 `.msstyles`, KDE), `comctl32`/`comctl32_v6` (which controls call uxtheme and which self-draw).
   - **Menus:** `win32k` `menu.c` and `user32` menu drawing. Windows 11 Win32 menus have rounded corners, a drop shadow, more padding, and themed hover through `MENU` parts.
   - **Existing apps:** `base/applications/systemsettings/` (`page_*.cpp`), `base/shell/filebrowser`, `shellframe`, `dll/win32/browseui`, and `taskmgr11`.
   - **Tests:** `modules/rostests/apitests/{uxtheme,comctl32,systemsettings,lnttheme}` and `winetests/{uxtheme,comctl32,user32}`.
2. Write `B-inventory.md` in your scratch directory: each surface, its file, its Windows 11 counterpart, the references and the existing tests.
3. **Windows 11 references.** Ask the user for one batch of screenshots at 100%, light and dark:
   - a classic Win32 window (Notepad) with the caption buttons in normal, hover and pressed state, the close button hovered (red), and maximized vs. restored;
   - the snap flyout (hover over maximize);
   - classic controls: the Windows 11 "Control Panel" style dialogs and the WinUI gallery;
   - menus;
   - a message box; the Open/Save dialog;
   - Settings pages: System, Bluetooth, Network, Personalization, Apps, Accounts, Time, Gaming, Accessibility, Privacy, Update;
   - File Explorer: home, a folder in details view, the context menu, and tabs;
   - Task Manager; Notepad; Calculator; Paint.
   Also measure on Windows 11, black-box: `GetSystemMetrics(SM_CYCAPTION, SM_CXSIZE, SM_CYSIZE, SM_CXFRAME, SM_CXPADDEDBORDER ...)` and `GetThemeMetric`/`GetThemePartSize` for `WINDOW`/`CAPTION`, `MINBUTTON`, `MAXBUTTON`, `CLOSEBUTTON` at 100% and 150%. Write a tiny probe exe that prints them, run it on Windows 11 and on LiberNT, and keep the Windows 11 output as the test expectation.

---

## B-1. Milestone: the window frame and caption buttons (the "- □ X" buttons)
- **Windows 11 title bar for standard windows:**
  - caption height and button sizes (the probe values from B-0, and the Microsoft "Title bar" design doc);
  - the three caption buttons, minimize, maximize/restore and close, drawn as Fluent glyphs: the genuine Fluent UI System Icons `subtract`, `square`/`square_multiple` and `dismiss`, in the right size, unmodified;
  - states: rest, hover (subtle fill), pressed, and inactive window (dimmed text and glyphs); close hover is the red critical fill with a white glyph, as observed on Windows 11;
  - left-aligned caption text with the app icon; no centered text.
- **Frame:**
  - a 1 px border in the accent or neutral stroke colour, honouring `DWMWA_BORDER_COLOR`/`DWMWA_CAPTION_COLOR`/`DWMWA_TEXT_COLOR` (AI-A implements the DWM side; you draw the caption to match);
  - the invisible resize borders (about 8 px outside, as on Windows 11 with DWM; check with `DwmGetWindowAttribute(DWMWA_EXTENDED_FRAME_BOUNDS)` against `GetWindowRect` on Windows 11);
  - dark mode caption when `DWMWA_USE_IMMERSIVE_DARK_MODE` is set, or for apps that follow the system theme.
- **Snap layouts hover:**
  - when the pointer rests on the maximize button, return `HTMAXBUTTON` from `WM_NCHITTEST`, and after the hover delay (observed on Windows 11) call AI-A's `LntShowSnapLayouts(hwnd, buttonRect)`;
  - apps that handle `WM_NCHITTEST` themselves and return `HTMAXBUTTON` (Windows 11's documented opt-in for custom title bars) get it too;
  - until AI-A ships the API, guard the call behind its existence (`GetProcAddress`), not with a flag in old code.
- **Behaviour must stay exactly Win32:**
  - `WM_NCHITTEST` codes; double-click to maximize; drag to move;
  - drag a maximized window down to restore;
  - right-click the caption for the system menu (Windows 11 style menu);
  - Alt+Space; `WM_SYSCOMMAND`;
  - `SC_*` hover tooltips ("Minimize", "Maximize", "Restore Down", "Close"), as observed;
  - tool windows (`WS_EX_TOOLWINDOW`) with a small caption;
  - dialogs: close button only;
  - `WS_EX_DLGMODALFRAME`; MDI children.
- **Custom title bar support:** `DwmExtendFrameIntoClientArea`, `WM_NCCALCSIZE` returning 0, and `DwmDefWindowProc` button hit-testing. Chrome, Firefox and VS Code use these.
- **Tests (user32/uxtheme apitests, extended):**
  - the metrics probe values match Windows 11 at 100% and 150%;
  - `WM_NCHITTEST` returns the right code at a grid of points over the caption, buttons and borders;
  - `DwmGetWindowAttribute(DWMWA_CAPTION_BUTTON_BOUNDS)` matches;
  - the button state machine (host test of the pure state logic);
  - pixel tests of the button glyph position at each DPI.
- **Performance:** hover changes repaint only the button, not the whole frame.

## B-2. Milestone: the Windows 11 visual style for every Win32 control
- **Build a new theme**, `media/themes/Fluent/` (name it with the user; `INFO_NEEDED` if unsure). It is an `.msstyles` that **we author from our own resources**: images rendered by our build from the tokens and Fluent icons. Never take Microsoft's `aero.msstyles` bitmaps.
  - Generate the part and state bitmaps at build time, with a host tool that renders them from the tokens, at 100/125/150/200%.
  - Or, better for crispness and performance, make `uxtheme` draw these parts procedurally with D2D from the tokens, the same way modern Windows draws many parts. Decide based on what `uxtheme` here supports. Measure both on the HP and pick the faster one that matches the screenshots.
- **Parts:**
  - `BUTTON` (push button, the default button with accent, check box, radio, group box);
  - `EDIT` (with the Windows 11 bottom accent line on focus), `COMBOBOX`, `LISTBOX`, `LISTVIEW` (rounded selection), `TREEVIEW`, `TAB`, `PROGRESS` (thin, rounded, accent), `TRACKBAR` (the slider: a round thumb with an accent inner dot), `SCROLLBAR` (thin overlay-style when idle and wider on hover, as on Windows 11, with Fluent arrows), `TOOLTIP` (rounded, with shadow), `HEADER`, `STATUS`, `TOOLBAR`, `REBAR`, `SPIN`, `DATEPICKER`, `MONTHCAL`, `LINK`, `NAVIGATION`/`ADDRESSBAND`, and `MENU`.
- **Menus and context menus (Win32):**
  - rounded corners and a drop shadow (DWM corner preference for the menu window);
  - item height and padding as observed;
  - hover is a rounded subtle fill inset from the edges;
  - check and radio marks and sub-menu chevrons as Fluent glyphs;
  - accelerator text right-aligned;
  - dark mode menus when the app or system is dark;
  - a fade-in animation as on Windows 11.
- **Dark mode for Win32 controls:** implement the documented behaviour of `SetWindowTheme(hwnd, L"DarkMode_Explorer", NULL)` and the `"DarkMode_CFD"` and `"DarkMode_ItemsView"` class names that Windows 11 inbox apps use. These are observable class names; their exact visuals come from screenshots.
- **System colours:** `GetSysColor` and `GetThemeSysColor` values in the new theme must match Windows 11's light theme (black-box probe), because many apps read them.
- **Keep the classic theme working** (no visual style), using the ClassicOS 2000 icons and no menu glyphs, as AGENTS.md requires.
- **Tests:**
  - `GetThemePartSize`, `GetThemeMargins` and `GetThemeColor` for each part and state, against the Windows 11 probe;
  - comctl32 winetests and apitests still pass;
  - a pixel test of each control in each state through a test harness window, compared with reference rectangles (don't compare whole bitmaps to Microsoft's; compare sizes, insets and colours at sample points).

## B-3. Milestone: dialogs and system UI
- **Message boxes:** the Windows 11 layout (icon, text, a bottom button strip on a secondary background).
- **Common file dialog (Open/Save):** reuse the File Explorer window parts from B-6 once they exist; until then, restyle the current one through the B-2 theme.
- **Colour and font dialogs:** themed.
- **Run dialog:** the Windows 11 look.
- **Shutdown dialog (Alt+F4 on the desktop), lock screen, sign-in screen and UAC prompt:**
  - the UAC prompt: blue-grey header, app name, publisher, a "Show more details" expander, and Yes/No; the secure desktop stays secure;
  - the lock and logon screens: big clock, background picture, user tile and password box (`logonui`/`msgina` UI parts only; don't touch the authentication logic).
- **Tests:**
  - `MessageBox` button IDs and keyboard defaults;
  - the dialog template sizes that apps rely on (`GetDialogBaseUnits`);
  - the file dialog `IFileDialog` behaviour (existing winetests).

## B-4. Milestone: the inbox apps
Do these first: **Task Manager** (`taskmgr11`; keep the uncommitted GPU filter changes there), **Notepad**, **Calculator**, **Paint**.
- Windows 11 layouts:
  - **Task Manager:** a left hamburger nav pane (Processes, Performance, App history, Startup, Users, Details, Services), a command bar, and Mica.
  - **Notepad:** tabs, a menu bar, and a status bar.
  - **Calculator:** the Standard and Scientific modes.
  - **Paint:** a toolbar ribbon.
- Use LntUI once AI-A delivers A1. Before that, style them with the B-2 theme.
- Keep every existing feature and command-line switch working. Extend each app's apitests.

## B-5. Milestone: Settings app (`base/applications/systemsettings`), on LntUI
- **Shell:**
  - a `NavigationView` with a left pane (user tile at the top, a search box, then the categories: System, Bluetooth & devices, Network & internet, Personalization, Apps, Accounts, Time & language, Gaming, Accessibility, Privacy & security, Update);
  - the content area: a page title, `SettingsCard`/`SettingsExpander` rows (icon, title, description, control on the right), and a breadcrumb for sub-pages;
  - a Mica window with a back button.
- **Pages:** port every existing `page_*.cpp` feature onto the new UI. Keep the backend logic and replace the drawing.
  - **System:** Display (brightness, scale, resolution, orientation, night light, multiple displays), Sound (output and input devices, volume), Notifications, Power & battery, Storage, About (device specs, `winver` info).
  - **Bluetooth & devices:** devices, mouse, touchpad, pen, typing, cameras (the existing LiberNT drivers).
  - **Network & internet:** Wi-Fi (list, connect, forget), Ethernet, airplane mode, proxy, advanced (adapters).
  - **Personalization:** background, colours (light/dark, accent: the registry keys AI-A's tokens read), themes, lock screen, Start, taskbar (the `TaskbarAl` alignment and the items AI-A's taskbar reads; agree the key names in your reports), fonts.
  - **Apps:** installed apps (uninstall through the registry `Uninstall` keys), default apps, startup.
  - **Accounts:** your info, sign-in options. **Time & language:** date and time, region, language. **Accessibility:** text size, visual effects (animation effects maps to `SPI_SETCLIENTAREAANIMATION`), contrast themes, mouse pointer.
  - **Update:** shows LiberNT's version. Don't fake Windows Update.
- **Search:** a page and setting registry (title, keywords, page URI). Expose it to AI-A's Start search through a small documented-shape API or data file. Agree on it through the user ("NEEDS FROM A").
- **URIs:** support `ms-settings:` URIs for the documented page names (`ms-settings:display`, `ms-settings:bluetooth`, `ms-settings:network-wifi`, `ms-settings:personalization-colors`, and so on, from Microsoft's documented `ms-settings` URI list). Apps launch these.
- **Tests:**
  - every `ms-settings:` URI opens the right page;
  - each setting writes the same registry or API result as Windows 11 (black-box: set it on Windows 11 and diff the registry);
  - UIA names;
  - keyboard navigation.

## B-6. Milestone: File Explorer window
- **Layout:**
  - tabs (`TabView`) in the title bar area, using the custom title bar from B-1;
  - the address bar as a breadcrumb, plus back, forward, up and refresh, and a search box;
  - the command bar (New, Cut, Copy, Paste, Rename, Share, Delete, Sort, View, the "..." overflow);
  - the navigation pane (Home, Gallery if supported, OneDrive hidden, This PC, drives, Network);
  - the content: Home (Quick access, Favorites, Recent), plus details, list, tiles and icon views with Windows 11 row heights and rounded selection;
  - the details and preview pane; the status bar (item count and the view toggles).
- **Context menu:**
  - the Windows 11 compact menu, with the top icon row (Cut, Copy, Rename, Share, Delete) and the main items;
  - "Show more options" (Shift+F10) shows the classic `IContextMenu` with all shell extensions, as on Windows 11.
- **Must keep working:**
  - all shell namespace behaviour (`IShellFolder`, `IShellView`, drag and drop, copy progress UI, which needs a Windows 11-style progress dialog);
  - keyboard shortcuts (Ctrl+T new tab, Ctrl+W, Alt+Up, F2, Ctrl+Shift+N, and so on);
  - `explorer.exe /select`, and opening folders from other apps.
- **Performance:** a folder of 10,000 files must scroll at 60 fps on the HP (virtualized `ListView`, async thumbnail and icon extraction). Measure it.
- **Tests:**
  - the shell32 and browseui apitests and winetests keep passing;
  - new tests for tab open and close, breadcrumb navigation, view mode persistence, and context-menu item lists matching Windows 11 for a file, a folder and a drive.

---

## Every milestone: the HP check (one trip)
Put on the stick:
1. All changed binaries.
2. `install-ui-B.cmd` and `restore-ui-B.cmd` (`PendingFileRenameOperations`).
3. `ui-check-B.cmd`, which takes `screencap` screenshots, runs `dwmprof` while the user hovers the caption buttons and drags or resizes a window, runs the metrics probe, and copies the logs.

Then tell the user what to click, in 3–6 short steps.

## Report after each milestone (short)
- What changed, what was dropped from the build, and the tests added with their pass counts (as read).
- The HP results: screenshots against Windows 11, frame times, and the probe output diff.
- Not checked, `INFO_NEEDED`, and "NEEDS FROM A".
- No commits unless the user asks.
