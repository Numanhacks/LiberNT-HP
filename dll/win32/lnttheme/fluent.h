/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows 11 Fluent procedural widget style backed by lntfluent.h tokens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/lnt/lntfluent.h>
#include <string>

namespace LntTheme
{

struct Pixels;

struct FluentPalette
{
    double ControlRadius;
    double OverlayRadius;
    double TextPrimary[4];
    double TextSecondary[4];
    double TextDisabled[4];
    double TextOnAccent[4];
    double ControlDefault[4];
    double ControlSecondary[4];
    double ControlTertiary[4];
    double ControlDisabled[4];
    double SubtleSecondary[4];
    double SubtleTertiary[4];
    double AccentDefault[4];
    double AccentSecondary[4];
    double AccentTertiary[4];
    double ControlStroke[4];
    double SurfaceStroke[4];
    double DividerStroke[4];
    double BgBase[4];
    double BgSecondary[4];
    double LayerDefault[4];
    double Critical[4];
};

void MakeFluentPalette(LNT_THEME Theme, FluentPalette &Palette);
bool FluentSupportsControl(const std::string &Control);

#ifndef LNT_FLUENT_HOST_TEST
bool RenderFluentControl(const FluentPalette &Palette, const std::string &Control, const std::string &State,
                         int Width, int Height, double Scale, Pixels &Target);
#endif

}
