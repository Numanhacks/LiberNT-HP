/*
 * PROJECT:     LiberNT UI framework
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Current theme, accent palette and high-contrast colours for the Fluent tokens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <lnt/lntfluent.h>

namespace
{

const WCHAR AccentKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
const WCHAR DwmKey[] = L"Software\\Microsoft\\Windows\\DWM";
const WCHAR PersonalizeKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

SRWLOCK StateLock = SRWLOCK_INIT;
INIT_ONCE StateOnce = INIT_ONCE_STATIC_INIT;
LNT_FLUENT_CONTEXT State;

void
LoadAccent(LNT_ACCENT_PALETTE *Palette)
{
    BYTE Data[32];
    DWORD Size = sizeof(Data);
    DWORD Abgr = 0;
    DWORD AbgrSize = sizeof(Abgr);

    if (RegGetValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Data, &Size) ==
            ERROR_SUCCESS &&
        LntFluentParseAccentPalette(Data, Size, Palette))
        return;
    LntFluentDefaultAccentPalette(Palette);
    if (RegGetValueW(HKEY_CURRENT_USER, DwmKey, L"AccentColor", RRF_RT_REG_DWORD, NULL, &Abgr, &AbgrSize) !=
        ERROR_SUCCESS)
        return;
    /* FIXME: Windows derives the shades from AccentColor by an undocumented rule; without AccentPalette every shade is the accent */
    for (unsigned Shade = 0; Shade < LNT_ACCENT_SHADE_COUNT; Shade++)
        Palette->Shade[Shade] = 0xFF000000u | ((Abgr & 0xFF) << 16) | (Abgr & 0xFF00) | ((Abgr >> 16) & 0xFF);
}

uint32_t
SystemArgb(int Index)
{
    const COLORREF Color = GetSysColor(Index);

    return 0xFF000000u | ((uint32_t)GetRValue(Color) << 16) | ((uint32_t)GetGValue(Color) << 8) | GetBValue(Color);
}

void
LoadState(LNT_FLUENT_CONTEXT *Context)
{
    LoadAccent(&Context->Accent);
    Context->SystemColor[LNT_SYSTEM_COLOR_WINDOW] = SystemArgb(COLOR_WINDOW);
    Context->SystemColor[LNT_SYSTEM_COLOR_WINDOW_TEXT] = SystemArgb(COLOR_WINDOWTEXT);
    Context->SystemColor[LNT_SYSTEM_COLOR_GRAY_TEXT] = SystemArgb(COLOR_GRAYTEXT);
    Context->SystemColor[LNT_SYSTEM_COLOR_BUTTON_FACE] = SystemArgb(COLOR_BTNFACE);
    Context->SystemColor[LNT_SYSTEM_COLOR_BUTTON_TEXT] = SystemArgb(COLOR_BTNTEXT);
}

BOOL CALLBACK
InitState(PINIT_ONCE, PVOID, PVOID *)
{
    LNT_FLUENT_CONTEXT Context;

    LoadState(&Context);
    AcquireSRWLockExclusive(&StateLock);
    State = Context;
    ReleaseSRWLockExclusive(&StateLock);
    return TRUE;
}

}

extern "C" void LNTAPI
LntFluentRefresh(void)
{
    LNT_FLUENT_CONTEXT Context;

    InitOnceExecuteOnce(&StateOnce, InitState, NULL, NULL);
    LoadState(&Context);
    AcquireSRWLockExclusive(&StateLock);
    State = Context;
    ReleaseSRWLockExclusive(&StateLock);
}

extern "C" uint32_t LNTAPI
LntFluentColor(LNT_THEME Theme, LNT_COLOR_ID Id)
{
    uint32_t Color;

    InitOnceExecuteOnce(&StateOnce, InitState, NULL, NULL);
    AcquireSRWLockShared(&StateLock);
    Color = LntFluentResolveColor(Theme, Id, &State);
    ReleaseSRWLockShared(&StateLock);
    return Color;
}

extern "C" LNT_THEME LNTAPI
LntFluentGetTheme(int SystemSurface)
{
    HIGHCONTRASTW Contrast = { sizeof(Contrast) };
    DWORD Light = 1;
    DWORD Size = sizeof(Light);

    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(Contrast), &Contrast, 0) &&
        (Contrast.dwFlags & HCF_HIGHCONTRASTON))
        return LNT_THEME_HIGH_CONTRAST;
    if (RegGetValueW(HKEY_CURRENT_USER, PersonalizeKey, SystemSurface ? L"SystemUsesLightTheme" : L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, NULL, &Light, &Size) != ERROR_SUCCESS)
        Light = 1;
    return Light ? LNT_THEME_LIGHT : LNT_THEME_DARK;
}

extern "C" int LNTAPI
LntFluentIsThemeChangeMessage(unsigned int Message, uintptr_t WParam, intptr_t LParam)
{
    UNREFERENCED_PARAMETER(WParam);

    switch (Message)
    {
        case WM_SETTINGCHANGE:
            return LParam != 0 && lstrcmpiW(reinterpret_cast<LPCWSTR>(LParam), L"ImmersiveColorSet") == 0;
        case WM_DWMCOLORIZATIONCOLORCHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
            return TRUE;
        default:
            return FALSE;
    }
}

extern "C" int LNTAPI
LntFluentAnimationsEnabled(void)
{
    BOOL Enabled = TRUE;

    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Enabled, 0))
        return TRUE;
    return Enabled ? TRUE : FALSE;
}
