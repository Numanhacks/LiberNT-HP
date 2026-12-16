/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows 11 Fluent procedural widget style backed by lntfluent.h tokens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef LNT_FLUENT_HOST_TEST
#include "lntthemep.h"
#include "painter.h"
#endif

#include "fluent.h"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace LntTheme
{

namespace
{

typedef uint32_t (LNTAPI *PFN_LNT_FLUENT_COLOR)(LNT_THEME, LNT_COLOR_ID);

void
UnpackArgb(uint32_t Argb, double Out[4])
{
    Out[0] = ((Argb >> 16) & 0xFF) / 255.0;
    Out[1] = ((Argb >> 8) & 0xFF) / 255.0;
    Out[2] = (Argb & 0xFF) / 255.0;
    Out[3] = ((Argb >> 24) & 0xFF) / 255.0;
}

uint32_t
FallbackFluentColor(LNT_THEME Theme, LNT_COLOR_ID Id)
{
    bool Dark = Theme == LNT_THEME_DARK;

    /* Source: WinUI 3 Common_themeresources_any.xaml (Light/Dark fallback when lntui.dll is not loaded) */
    switch (Id)
    {
        case LNT_COLOR_TEXT_FILL_PRIMARY: return Dark ? 0xFFFFFFFFu : 0xE4000000u;
        case LNT_COLOR_TEXT_FILL_SECONDARY: return Dark ? 0xC5FFFFFFu : 0x9E000000u;
        case LNT_COLOR_TEXT_FILL_DISABLED: return Dark ? 0x5DFFFFFFu : 0x5C000000u;
        case LNT_COLOR_TEXT_ON_ACCENT_FILL_PRIMARY: return Dark ? 0xFF000000u : 0xFFFFFFFFu;
        case LNT_COLOR_CONTROL_FILL_DEFAULT: return Dark ? 0x0FFFFFFFu : 0xB3FFFFFFu;
        case LNT_COLOR_CONTROL_FILL_SECONDARY: return Dark ? 0x15FFFFFFu : 0x80F9F9F9u;
        case LNT_COLOR_CONTROL_FILL_TERTIARY: return Dark ? 0x08FFFFFFu : 0x4DF9F9F9u;
        case LNT_COLOR_CONTROL_FILL_DISABLED: return Dark ? 0x0BFFFFFFu : 0x4DF9F9F9u;
        case LNT_COLOR_SUBTLE_FILL_SECONDARY: return Dark ? 0x0FFFFFFFu : 0x09000000u;
        case LNT_COLOR_SUBTLE_FILL_TERTIARY: return Dark ? 0x0AFFFFFFu : 0x06000000u;
        case LNT_COLOR_ACCENT_FILL_DEFAULT: return Dark ? 0xFF60CDFFu : 0xFF005FB8u;
        case LNT_COLOR_ACCENT_FILL_SECONDARY: return Dark ? 0xE660CDFFu : 0xE6005FB8u;
        case LNT_COLOR_ACCENT_FILL_TERTIARY: return Dark ? 0xCC60CDFFu : 0xCC005FB8u;
        case LNT_COLOR_CONTROL_STROKE_DEFAULT: return Dark ? 0x12FFFFFFu : 0x0F000000u;
        case LNT_COLOR_SURFACE_STROKE_FLYOUT: return Dark ? 0x33000000u : 0x0F000000u;
        case LNT_COLOR_DIVIDER_STROKE_DEFAULT: return Dark ? 0x15FFFFFFu : 0x0F000000u;
        case LNT_COLOR_SOLID_BACKGROUND_FILL_BASE: return Dark ? 0xFF202020u : 0xFFF3F3F3u;
        case LNT_COLOR_SOLID_BACKGROUND_FILL_SECONDARY: return Dark ? 0xFF1C1C1Cu : 0xFFEEEEEEu;
        case LNT_COLOR_LAYER_FILL_DEFAULT: return Dark ? 0x0DFFFFFFu : 0x80FFFFFFu;
        case LNT_COLOR_SYSTEM_FILL_CRITICAL: return Dark ? 0xFFFF99A4u : 0xFFC42B1Cu;
        default: return Dark ? 0xFF202020u : 0xFFF3F3F3u;
    }
}

void
ResolveToken(LNT_THEME Theme, LNT_COLOR_ID Id, double Out[4])
{
    uint32_t Argb = 0;
#if defined(_WIN32) && !defined(LNT_FLUENT_HOST_TEST)
    HMODULE Mod = GetModuleHandleW(L"lntui.dll");
    PFN_LNT_FLUENT_COLOR Fn = Mod ? reinterpret_cast<PFN_LNT_FLUENT_COLOR>(GetProcAddress(Mod, "LntFluentColor")) : NULL;
    if (Fn)
        Argb = Fn(Theme, Id);
#endif
    if (!Argb)
        Argb = FallbackFluentColor(Theme, Id);
    UnpackArgb(Argb, Out);
}

bool
HasToken(const std::string &State, const char *Token)
{
    return State.find(Token) != std::string::npos;
}

}

void
MakeFluentPalette(LNT_THEME Theme, FluentPalette &Palette)
{
    Palette.ControlRadius = LNT_CONTROL_CORNER_RADIUS;
    Palette.OverlayRadius = LNT_OVERLAY_CORNER_RADIUS;
    ResolveToken(Theme, LNT_COLOR_TEXT_FILL_PRIMARY, Palette.TextPrimary);
    ResolveToken(Theme, LNT_COLOR_TEXT_FILL_SECONDARY, Palette.TextSecondary);
    ResolveToken(Theme, LNT_COLOR_TEXT_FILL_DISABLED, Palette.TextDisabled);
    ResolveToken(Theme, LNT_COLOR_TEXT_ON_ACCENT_FILL_PRIMARY, Palette.TextOnAccent);
    ResolveToken(Theme, LNT_COLOR_CONTROL_FILL_DEFAULT, Palette.ControlDefault);
    ResolveToken(Theme, LNT_COLOR_CONTROL_FILL_SECONDARY, Palette.ControlSecondary);
    ResolveToken(Theme, LNT_COLOR_CONTROL_FILL_TERTIARY, Palette.ControlTertiary);
    ResolveToken(Theme, LNT_COLOR_CONTROL_FILL_DISABLED, Palette.ControlDisabled);
    ResolveToken(Theme, LNT_COLOR_SUBTLE_FILL_SECONDARY, Palette.SubtleSecondary);
    ResolveToken(Theme, LNT_COLOR_SUBTLE_FILL_TERTIARY, Palette.SubtleTertiary);
    ResolveToken(Theme, LNT_COLOR_ACCENT_FILL_DEFAULT, Palette.AccentDefault);
    ResolveToken(Theme, LNT_COLOR_ACCENT_FILL_SECONDARY, Palette.AccentSecondary);
    ResolveToken(Theme, LNT_COLOR_ACCENT_FILL_TERTIARY, Palette.AccentTertiary);
    ResolveToken(Theme, LNT_COLOR_CONTROL_STROKE_DEFAULT, Palette.ControlStroke);
    ResolveToken(Theme, LNT_COLOR_SURFACE_STROKE_FLYOUT, Palette.SurfaceStroke);
    ResolveToken(Theme, LNT_COLOR_DIVIDER_STROKE_DEFAULT, Palette.DividerStroke);
    ResolveToken(Theme, LNT_COLOR_SOLID_BACKGROUND_FILL_BASE, Palette.BgBase);
    ResolveToken(Theme, LNT_COLOR_SOLID_BACKGROUND_FILL_SECONDARY, Palette.BgSecondary);
    ResolveToken(Theme, LNT_COLOR_LAYER_FILL_DEFAULT, Palette.LayerDefault);
    ResolveToken(Theme, LNT_COLOR_SYSTEM_FILL_CRITICAL, Palette.Critical);
}

bool
FluentSupportsControl(const std::string &Control)
{
    static const char *const Supported[] = {
        "button", "edit", "checkbox", "radiobutton", "menuitem", "menuframe",
        "framebackground", "tooltip", "separator", "progressbar", "progresschunk",
        "slidergroove", "sliderhandle", "scrollbarhandle", "listitem", "treeitem", "tab"
    };
    for (const char *Name : Supported)
    {
        if (Control == Name)
            return true;
    }
    return false;
}

#ifndef LNT_FLUENT_HOST_TEST
bool
RenderFluentControl(const FluentPalette &Palette, const std::string &Control, const std::string &State,
                    int Width, int Height, double Scale, Pixels &Target)
{
    if (!FluentSupportsControl(Control) || Width <= 0 || Height <= 0 || Scale <= 0.0)
        return false;

    Target.Resize(Width, Height);
    std::memset(Target.Data.data(), 0, Target.Data.size() * sizeof(UINT32));
    LNT_PAINTER *P = LntPainterCreate(Target.Data.data(), Width, Height, Scale);
    if (!P)
        return false;

    double W = Width / Scale;
    double H = Height / Scale;
    bool Hot = HasToken(State, "hot") || HasToken(State, "hover");
    bool Pressed = HasToken(State, "pressed") || HasToken(State, "down");
    bool Disabled = HasToken(State, "disabled");
    bool Checked = HasToken(State, "checked") || HasToken(State, "selected");
    bool Focused = HasToken(State, "focus") || HasToken(State, "default");

    if (Control == "button")
    {
        const double *Fill = Disabled ? Palette.ControlDisabled
                           : Focused ? (Pressed ? Palette.AccentTertiary : Hot ? Palette.AccentSecondary : Palette.AccentDefault)
                           : Pressed ? Palette.ControlTertiary
                           : Hot ? Palette.ControlSecondary
                           : Palette.ControlDefault;
        LntPainterSetBrush(P, Fill);
        LntPainterSetPen(P, Palette.ControlStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterRoundedRect(P, 0.5, 0.5, W - 1.0, H - 1.0, Palette.ControlRadius);
    }
    else if (Control == "edit")
    {
        LntPainterSetBrush(P, Disabled ? Palette.ControlDisabled : Palette.ControlDefault);
        LntPainterSetPen(P, Palette.ControlStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterRoundedRect(P, 0.5, 0.5, W - 1.0, H - 1.0, Palette.ControlRadius);
        if (Focused && !Disabled)
        {
            LntPainterSetNoPen(P);
            LntPainterSetBrush(P, Palette.AccentDefault);
            LntPainterRoundedRect(P, 1.0, H - 2.5, W - 2.0, 2.0, 1.0);
        }
    }
    else if (Control == "checkbox")
    {
        LntPainterSetBrush(P, Checked ? (Disabled ? Palette.ControlDisabled : Palette.AccentDefault)
                                      : (Hot ? Palette.ControlSecondary : Palette.ControlDefault));
        LntPainterSetPen(P, Checked ? Palette.AccentDefault : Palette.ControlStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterRoundedRect(P, 1.0, 1.0, W - 2.0, H - 2.0, Palette.ControlRadius);
        if (Checked)
        {
            double Pts[6] = { W * 0.25, H * 0.52, W * 0.43, H * 0.70, W * 0.76, H * 0.32 };
            LntPainterSetNoBrush(P);
            LntPainterSetPen(P, Palette.TextOnAccent, 1.6, LntPenJoinRound, LntPenCapRound);
            LntPainterPolyline(P, Pts, 3);
        }
    }
    else if (Control == "radiobutton")
    {
        LntPainterSetBrush(P, Checked ? (Disabled ? Palette.ControlDisabled : Palette.AccentDefault)
                                      : (Hot ? Palette.ControlSecondary : Palette.ControlDefault));
        LntPainterSetPen(P, Checked ? Palette.AccentDefault : Palette.ControlStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterEllipse(P, 1.0, 1.0, W - 2.0, H - 2.0);
        if (Checked)
        {
            double Dot = (std::min)(W, H) * 0.42;
            LntPainterSetNoPen(P);
            LntPainterSetBrush(P, Palette.TextOnAccent);
            LntPainterEllipse(P, (W - Dot) / 2.0, (H - Dot) / 2.0, Dot, Dot);
        }
    }
    else if (Control == "menuitem")
    {
        if ((Hot || Pressed) && !Disabled)
        {
            LntPainterSetNoPen(P);
            LntPainterSetBrush(P, Pressed ? Palette.SubtleTertiary : Palette.SubtleSecondary);
            LntPainterRoundedRect(P, 4.0, 2.0, W - 8.0, H - 4.0, Palette.ControlRadius);
        }
    }
    else if (Control == "menuframe" || Control == "tooltip")
    {
        double R = Control == "menuframe" ? Palette.OverlayRadius : LNT_TOOLTIP_CORNER_RADIUS;
        LntPainterSetBrush(P, Palette.BgBase);
        LntPainterSetPen(P, Palette.SurfaceStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterRoundedRect(P, 0.5, 0.5, W - 1.0, H - 1.0, R);
    }
    else if (Control == "framebackground")
    {
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, Palette.BgBase);
        LntPainterRect(P, 0.0, 0.0, W, H);
    }
    else if (Control == "separator")
    {
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, Palette.DividerStroke);
        LntPainterRect(P, 0.0, H * 0.5 - 0.5, W, 1.0);
    }
    else if (Control == "progressbar")
    {
        double TrackH = (std::min)(H, 4.0);
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, Palette.ControlStroke);
        LntPainterRoundedRect(P, 0.0, (H - TrackH) / 2.0, W, TrackH, TrackH / 2.0);
    }
    else if (Control == "progresschunk")
    {
        double TrackH = (std::min)(H, 4.0);
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, Palette.AccentDefault);
        LntPainterRoundedRect(P, 0.0, (H - TrackH) / 2.0, W, TrackH, TrackH / 2.0);
    }
    else if (Control == "slidergroove")
    {
        double TrackH = (std::min)(H, 4.0);
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, Palette.ControlStroke);
        LntPainterRoundedRect(P, 0.0, (H - TrackH) / 2.0, W, TrackH, TrackH / 2.0);
    }
    else if (Control == "sliderhandle")
    {
        double Outer = (std::min)(W, H) - 2.0;
        double Inner = Outer * (Pressed ? 0.42 : Hot ? 0.58 : 0.50);
        LntPainterSetBrush(P, Palette.BgBase);
        LntPainterSetPen(P, Palette.ControlStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterEllipse(P, (W - Outer) / 2.0, (H - Outer) / 2.0, Outer, Outer);
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, Disabled ? Palette.ControlDisabled : Palette.AccentDefault);
        LntPainterEllipse(P, (W - Inner) / 2.0, (H - Inner) / 2.0, Inner, Inner);
    }
    else if (Control == "scrollbarhandle")
    {
        double Inset = (Hot || Pressed) ? 2.0 : 4.0;
        LntPainterSetNoPen(P);
        LntPainterSetBrush(P, (Hot || Pressed) ? Palette.TextSecondary : Palette.TextDisabled);
        LntPainterRoundedRect(P, Inset, Inset, W - 2.0 * Inset, H - 2.0 * Inset, 3.0);
    }
    else if (Control == "listitem" || Control == "treeitem")
    {
        if (Checked || Hot)
        {
            LntPainterSetNoPen(P);
            LntPainterSetBrush(P, Checked ? Palette.SubtleTertiary : Palette.SubtleSecondary);
            LntPainterRoundedRect(P, 2.0, 1.0, W - 4.0, H - 2.0, Palette.ControlRadius);
            if (Checked)
            {
                LntPainterSetBrush(P, Palette.AccentDefault);
                LntPainterRoundedRect(P, 2.0, H * 0.25, 3.0, H * 0.5, 1.5);
            }
        }
    }
    else if (Control == "tab")
    {
        LntPainterSetBrush(P, Checked ? Palette.LayerDefault : Hot ? Palette.SubtleSecondary : Palette.BgSecondary);
        LntPainterSetPen(P, Palette.ControlStroke, 1.0, LntPenJoinRound, LntPenCapRound);
        LntPainterCornerRect(P, 0.5, 0.5, W - 1.0, H - 1.0, LNT_CORNER_TOP_LEFT | LNT_CORNER_TOP_RIGHT,
                             Palette.ControlRadius);
        if (Checked)
        {
            LntPainterSetNoPen(P);
            LntPainterSetBrush(P, Palette.AccentDefault);
            LntPainterRoundedRect(P, 4.0, H - 3.0, W - 8.0, 2.0, 1.0);
        }
    }

    LntPainterDestroy(P);
    return true;
}
#endif

}
