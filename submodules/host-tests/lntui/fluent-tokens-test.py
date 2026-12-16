#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Every Fluent token resolves in every theme and the accent shades follow the Windows 11 palette layout
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=pathlib.Path, required=True)
parser.add_argument("--cxx", required=True)
args = parser.parse_args()
header = args.root / "sdk/include/libernt/lnt/lntfluent.h"
tokens = args.root / "dll/win32/lntui/tokens.cpp"
ids = [i for i in re.findall(r"^\s+(LNT_COLOR_\w+),", header.read_text(), re.M) if i != "LNT_COLOR_COUNT"]
if len(ids) != 53:
    raise SystemExit("unexpected colour ID count %d" % len(ids))


def winui_name(identifier):
    words = "".join(w.capitalize() for w in identifier[len("LNT_COLOR_"):].split("_"))
    return words.replace("Fill", "FillColor", 1).replace("Stroke", "StrokeColor", 1)


names = ",\n".join('{ %s, "%s" }' % (i, winui_name(i)) for i in ids)
fixture = r"""
#include <lnt/lntfluent.h>
#include <cassert>
#include <cmath>
#include <cstring>

static const struct { LNT_COLOR_ID Id; const char *Name; } Names[] = {
""" + names + r"""
};

int main()
{
    /* AccentPalette bytes and UISettings shades observed on Windows 11 with the default blue accent */
    static const uint8_t Observed[32] = {
        0x99, 0xEB, 0xFF, 0x00, 0x4C, 0xC2, 0xFF, 0x00, 0x00, 0x91, 0xF8, 0x00, 0x00, 0x78, 0xD4, 0x00,
        0x00, 0x67, 0xC0, 0x00, 0x00, 0x3E, 0x92, 0x00, 0x00, 0x1A, 0x68, 0x00, 0xF7, 0x63, 0x0C, 0x00 };
    static const uint32_t Shades[LNT_ACCENT_SHADE_COUNT] = {
        0xFF99EBFF, 0xFF4CC2FF, 0xFF0091F8, 0xFF0078D4, 0xFF0067C0, 0xFF003E92, 0xFF001A68 };
    LNT_FLUENT_CONTEXT Context;
    LNT_ACCENT_PALETTE Default;

    std::memset(&Context, 0, sizeof(Context));
    assert(LntFluentParseAccentPalette(Observed, sizeof(Observed), &Context.Accent));
    for (int Shade = 0; Shade < LNT_ACCENT_SHADE_COUNT; Shade++)
        assert(Context.Accent.Shade[Shade] == Shades[Shade]);
    LntFluentDefaultAccentPalette(&Default);
    assert(std::memcmp(&Default, &Context.Accent, sizeof(Default)) == 0);
    assert(!LntFluentParseAccentPalette(Observed, 28, &Default));
    assert(!LntFluentParseAccentPalette(NULL, 32, &Default));

    Context.SystemColor[LNT_SYSTEM_COLOR_WINDOW] = 0x000000;
    Context.SystemColor[LNT_SYSTEM_COLOR_WINDOW_TEXT] = 0xFFFFFF;
    Context.SystemColor[LNT_SYSTEM_COLOR_GRAY_TEXT] = 0x3FF23F;
    Context.SystemColor[LNT_SYSTEM_COLOR_BUTTON_FACE] = 0x202020;
    Context.SystemColor[LNT_SYSTEM_COLOR_BUTTON_TEXT] = 0x00FFFF;

    assert(sizeof(Names) / sizeof(Names[0]) == LNT_COLOR_COUNT);
    for (unsigned Index = 0; Index < LNT_COLOR_COUNT; Index++)
    {
        assert(Names[Index].Id == (LNT_COLOR_ID)Index);
        assert(LntFluentColorName(Names[Index].Id) != NULL);
        assert(std::strcmp(LntFluentColorName(Names[Index].Id), Names[Index].Name) == 0);
        for (int Theme = 0; Theme < LNT_THEME_COUNT; Theme++)
        {
            uint32_t Color = LntFluentResolveColor((LNT_THEME)Theme, (LNT_COLOR_ID)Index, &Context);
            assert(Color != 0);
        }
    }
    assert(LntFluentColorName(LNT_COLOR_COUNT) == NULL);
    assert(LntFluentResolveColor(LNT_THEME_COUNT, LNT_COLOR_TEXT_FILL_PRIMARY, &Context) == 0);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_COUNT, &Context) == 0);

    /* Common_themeresources_any.xaml at microsoft-ui-xaml 665c9dc */
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_TEXT_FILL_PRIMARY, &Context) == 0xE4000000);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_TEXT_FILL_PRIMARY, &Context) == 0xFFFFFFFF);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_TEXT_FILL_SECONDARY, &Context) == 0x9E000000);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_TEXT_FILL_SECONDARY, &Context) == 0xC5FFFFFF);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_SOLID_BACKGROUND_FILL_BASE, &Context) == 0xFFF3F3F3);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_SOLID_BACKGROUND_FILL_BASE, &Context) == 0xFF202020);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_CONTROL_FILL_DEFAULT, &Context) == 0xB3FFFFFF);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_CONTROL_FILL_DEFAULT, &Context) == 0x0FFFFFFF);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_CONTROL_STROKE_DEFAULT, &Context) == 0x0F000000);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_LAYER_FILL_DEFAULT, &Context) == 0x4C3A3A3A);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_SMOKE_FILL_DEFAULT, &Context) == 0x4D000000);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_SYSTEM_FILL_CRITICAL, &Context) == 0xFFC42B1C);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_SYSTEM_FILL_CRITICAL, &Context) == 0xFFFF99A4);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_FOCUS_STROKE_OUTER, &Context) == 0xE4000000);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_FOCUS_STROKE_INNER, &Context) == 0xB3000000);

    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_ACCENT_FILL_DEFAULT, &Context) == 0xFF0067C0);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_ACCENT_FILL_SECONDARY, &Context) == 0xE60067C0);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_ACCENT_FILL_TERTIARY, &Context) == 0xCC0067C0);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_ACCENT_FILL_DEFAULT, &Context) == 0xFF4CC2FF);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_ACCENT_TEXT_FILL_PRIMARY, &Context) == 0xFF003E92);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_ACCENT_TEXT_FILL_PRIMARY, &Context) == 0xFF99EBFF);
    assert(LntFluentResolveColor(LNT_THEME_LIGHT, LNT_COLOR_SYSTEM_FILL_ATTENTION, &Context) == 0xFF0078D4);
    assert(LntFluentResolveColor(LNT_THEME_DARK, LNT_COLOR_SYSTEM_FILL_ATTENTION, &Context) == 0xFF4CC2FF);

    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_TEXT_FILL_PRIMARY, &Context) == 0xFFFFFFFF);
    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_TEXT_FILL_DISABLED, &Context) == 0xFF3FF23F);
    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_CONTROL_FILL_DEFAULT, &Context) == 0xFF202020);
    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_CONTROL_STROKE_DEFAULT, &Context) == 0xFF00FFFF);
    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_ACCENT_FILL_DEFAULT, &Context) == 0xFF000000);
    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_SUBTLE_FILL_TRANSPARENT, &Context) == 0x00FFFFFF);
    assert(LntFluentResolveColor(LNT_THEME_HIGH_CONTRAST, LNT_COLOR_FOCUS_STROKE_INNER, &Context) == 0xFF000000);

    /* learn.microsoft.com typography type ramp */
    const LNT_TYPE_STYLE *Body = LntFluentTypeStyle(LNT_TYPE_BODY);
    const LNT_TYPE_STYLE *Display = LntFluentTypeStyle(LNT_TYPE_DISPLAY);
    assert(Body && Body->Size == 14.0f && Body->LineHeight == 20.0f && Body->Weight == 400);
    assert(LntFluentTypeStyle(LNT_TYPE_BODY_STRONG)->Weight == 600);
    assert(LntFluentTypeStyle(LNT_TYPE_CAPTION)->Size == 12.0f && LntFluentTypeStyle(LNT_TYPE_CAPTION)->LineHeight == 16.0f);
    assert(LntFluentTypeStyle(LNT_TYPE_SUBTITLE)->Size == 20.0f && LntFluentTypeStyle(LNT_TYPE_SUBTITLE)->LineHeight == 28.0f);
    assert(LntFluentTypeStyle(LNT_TYPE_TITLE)->Size == 28.0f && LntFluentTypeStyle(LNT_TYPE_TITLE)->LineHeight == 36.0f);
    assert(LntFluentTypeStyle(LNT_TYPE_TITLE_LARGE)->Size == 40.0f && LntFluentTypeStyle(LNT_TYPE_TITLE_LARGE)->LineHeight == 52.0f);
    assert(Display && Display->Size == 68.0f && Display->LineHeight == 92.0f && Display->Weight == 600);
    assert(LntFluentTypeStyle(LNT_TYPE_COUNT) == NULL);

    /* Easing: endpoints, monotonic, and the documented cubic-bezier control points */
    for (int Curve = 0; Curve < LNT_EASING_COUNT; Curve++)
    {
        float Last = 0.0f;
        assert(LntFluentEvaluateEasing((LNT_EASING)Curve, 0.0f) == 0.0f);
        assert(LntFluentEvaluateEasing((LNT_EASING)Curve, 1.0f) == 1.0f);
        assert(LntFluentEvaluateEasing((LNT_EASING)Curve, -1.0f) == 0.0f);
        assert(LntFluentEvaluateEasing((LNT_EASING)Curve, 2.0f) == 1.0f);
        for (int Step = 1; Step < 100; Step++)
        {
            float Value = LntFluentEvaluateEasing((LNT_EASING)Curve, Step / 100.0f);
            assert(Value >= Last - 1e-6f && Value <= 1.0f);
            Last = Value;
        }
    }
    assert(std::fabs(LntFluentEvaluateEasing(LNT_EASING_LINEAR, 0.3f) - 0.3f) < 1e-4f);
    assert(LntFluentEvaluateEasing(LNT_EASING_FAST_OUT_SLOW_IN, 0.5f) > 0.8f);
    assert(LntFluentEvaluateEasing(LNT_EASING_SLOW_OUT_FAST_IN, 0.5f) < 0.2f);
    const LNT_BEZIER *Enter = LntFluentEasingCurve(LNT_EASING_FAST_OUT_SLOW_IN);
    assert(Enter->X1 == 0.0f && Enter->Y1 == 0.0f && Enter->X2 == 0.0f && Enter->Y2 == 1.0f);
    const LNT_BEZIER *Exit = LntFluentEasingCurve(LNT_EASING_SLOW_OUT_FAST_IN);
    assert(Exit->X1 == 1.0f && Exit->Y1 == 0.0f && Exit->X2 == 1.0f && Exit->Y2 == 1.0f);
    assert(LntFluentEasingCurve(LNT_EASING_COUNT) == NULL);
    assert(LNT_DURATION_NORMAL_MS == 250 && LNT_DURATION_FAST_MS == 167 && LNT_DURATION_FASTER_MS == 83);
    assert(LNT_CONTROL_CORNER_RADIUS == 4 && LNT_OVERLAY_CORNER_RADIUS == 8 && LNT_WINDOW_CORNER_RADIUS == 8);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    (temp / "test.cpp").write_text(fixture)
    exe = temp / "test.exe"
    subprocess.run([args.cxx, "-std=c++17", "-UNDEBUG", "-I", str(args.root / "sdk/include/libernt"),
                    str(temp / "test.cpp"), str(tokens), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("lntui Fluent tokens: OK")
