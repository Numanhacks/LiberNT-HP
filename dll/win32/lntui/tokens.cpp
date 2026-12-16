/*
 * PROJECT:     LiberNT UI framework
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fluent design token tables and their pure lookups
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <lnt/lntfluent.h>
#include <assert.h>

namespace
{

enum TokenKind
{
    TokenLiteral,
    TokenAccent,
    TokenSystem
};

struct TokenValue
{
    TokenKind Kind;
    uint32_t Value;
    uint8_t Alpha;
};

struct ColorToken
{
    const char *Name;
    TokenValue Theme[LNT_THEME_COUNT];
};

#define LIT(Argb) { TokenLiteral, (Argb), 0xFF }
#define ACC(Shade, Alpha) { TokenAccent, (Shade), (Alpha) }
#define SYS(Index) { TokenSystem, (Index), 0xFF }

/* Source: microsoft-ui-xaml 665c9dc, controls/dev/CommonStyles/Common_themeresources_any.xaml (Light, Default, HighContrast brushes) */
const ColorToken ColorTokens[] =
{
    { "TextFillColorPrimary", { LIT(0xE4000000), LIT(0xFFFFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "TextFillColorSecondary", { LIT(0x9E000000), LIT(0xC5FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "TextFillColorTertiary", { LIT(0x72000000), LIT(0x87FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "TextFillColorDisabled", { LIT(0x5C000000), LIT(0x5DFFFFFF), SYS(LNT_SYSTEM_COLOR_GRAY_TEXT) } },
    { "AccentTextFillColorPrimary", { ACC(LNT_ACCENT_DARK2, 0xFF), ACC(LNT_ACCENT_LIGHT3, 0xFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "AccentTextFillColorSecondary", { ACC(LNT_ACCENT_DARK3, 0xFF), ACC(LNT_ACCENT_LIGHT3, 0xFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "AccentTextFillColorTertiary", { ACC(LNT_ACCENT_DARK1, 0xFF), ACC(LNT_ACCENT_LIGHT2, 0xFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "AccentTextFillColorDisabled", { LIT(0x5C000000), LIT(0x5DFFFFFF), SYS(LNT_SYSTEM_COLOR_GRAY_TEXT) } },
    { "TextOnAccentFillColorPrimary", { LIT(0xFFFFFFFF), LIT(0xFF000000), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "TextOnAccentFillColorSecondary", { LIT(0xB3FFFFFF), LIT(0x80000000), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "TextOnAccentFillColorDisabled", { LIT(0xFFFFFFFF), LIT(0x87FFFFFF), SYS(LNT_SYSTEM_COLOR_GRAY_TEXT) } },
    { "ControlFillColorDefault", { LIT(0xB3FFFFFF), LIT(0x0FFFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "ControlFillColorSecondary", { LIT(0x80F9F9F9), LIT(0x15FFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "ControlFillColorTertiary", { LIT(0x4DF9F9F9), LIT(0x08FFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "ControlFillColorDisabled", { LIT(0x4DF9F9F9), LIT(0x0BFFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "ControlFillColorTransparent", { LIT(0x00FFFFFF), LIT(0x00FFFFFF), LIT(0x00FFFFFF) } },
    { "SubtleFillColorTransparent", { LIT(0x00FFFFFF), LIT(0x00FFFFFF), LIT(0x00FFFFFF) } },
    { "SubtleFillColorSecondary", { LIT(0x09000000), LIT(0x0FFFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "SubtleFillColorTertiary", { LIT(0x06000000), LIT(0x0AFFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "SubtleFillColorDisabled", { LIT(0x00FFFFFF), LIT(0x00FFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_FACE) } },
    { "AccentFillColorDefault", { ACC(LNT_ACCENT_DARK1, 0xFF), ACC(LNT_ACCENT_LIGHT2, 0xFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "AccentFillColorSecondary", { ACC(LNT_ACCENT_DARK1, 0xE6), ACC(LNT_ACCENT_LIGHT2, 0xE6), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "AccentFillColorTertiary", { ACC(LNT_ACCENT_DARK1, 0xCC), ACC(LNT_ACCENT_LIGHT2, 0xCC), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "AccentFillColorDisabled", { LIT(0x37000000), LIT(0x28FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "AccentFillColorSelectedTextBackground", { ACC(LNT_ACCENT_BASE, 0xFF), ACC(LNT_ACCENT_BASE, 0xFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "ControlStrokeColorDefault", { LIT(0x0F000000), LIT(0x12FFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_TEXT) } },
    { "ControlStrokeColorSecondary", { LIT(0x29000000), LIT(0x18FFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_TEXT) } },
    { "ControlStrokeColorOnAccentDefault", { LIT(0x14FFFFFF), LIT(0x14FFFFFF), SYS(LNT_SYSTEM_COLOR_BUTTON_TEXT) } },
    { "CardStrokeColorDefault", { LIT(0x0F000000), LIT(0x19000000), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SurfaceStrokeColorDefault", { LIT(0x66757575), LIT(0x66757575), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SurfaceStrokeColorFlyout", { LIT(0x0F000000), LIT(0x33000000), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "DividerStrokeColorDefault", { LIT(0x0F000000), LIT(0x15FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "FocusStrokeColorOuter", { LIT(0xE4000000), LIT(0xFFFFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "FocusStrokeColorInner", { LIT(0xB3FFFFFF), LIT(0xB3000000), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "CardBackgroundFillColorDefault", { LIT(0xB3FFFFFF), LIT(0x0DFFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "CardBackgroundFillColorSecondary", { LIT(0x80F6F6F6), LIT(0x08FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SmokeFillColorDefault", { LIT(0x4D000000), LIT(0x4D000000), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "LayerFillColorDefault", { LIT(0x80FFFFFF), LIT(0x4C3A3A3A), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "LayerFillColorAlt", { LIT(0xFFFFFFFF), LIT(0x0DFFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SolidBackgroundFillColorBase", { LIT(0xFFF3F3F3), LIT(0xFF202020), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SolidBackgroundFillColorSecondary", { LIT(0xFFEEEEEE), LIT(0xFF1C1C1C), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SolidBackgroundFillColorTertiary", { LIT(0xFFF9F9F9), LIT(0xFF282828), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SolidBackgroundFillColorQuarternary", { LIT(0xFFFFFFFF), LIT(0xFF2C2C2C), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SystemFillColorAttention", { ACC(LNT_ACCENT_BASE, 0xFF), ACC(LNT_ACCENT_LIGHT2, 0xFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SystemFillColorSuccess", { LIT(0xFF0F7B0F), LIT(0xFF6CCB5F), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SystemFillColorCaution", { LIT(0xFF9D5D00), LIT(0xFFFCE100), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SystemFillColorCritical", { LIT(0xFFC42B1C), LIT(0xFFFF99A4), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SystemFillColorNeutral", { LIT(0x72000000), LIT(0x8BFFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW_TEXT) } },
    { "SystemFillColorAttentionBackground", { LIT(0x80F6F6F6), LIT(0x08FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SystemFillColorSuccessBackground", { LIT(0xFFDFF6DD), LIT(0xFF393D1B), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SystemFillColorCautionBackground", { LIT(0xFFFFF4CE), LIT(0xFF433519), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SystemFillColorCriticalBackground", { LIT(0xFFFDE7E9), LIT(0xFF442726), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
    { "SystemFillColorNeutralBackground", { LIT(0x06000000), LIT(0x08FFFFFF), SYS(LNT_SYSTEM_COLOR_WINDOW) } },
};

static_assert(sizeof(ColorTokens) / sizeof(ColorTokens[0]) == LNT_COLOR_COUNT, "every colour ID needs a token");

/* Source: AccentPalette and UISettings.GetColorValue observed on Windows 11 with the default blue accent */
const LNT_ACCENT_PALETTE DefaultAccent =
{
    { 0xFF99EBFF, 0xFF4CC2FF, 0xFF0091F8, 0xFF0078D4, 0xFF0067C0, 0xFF003E92, 0xFF001A68 }
};

/* Source: learn.microsoft.com/windows/apps/design/signature-experiences/typography */
const LNT_TYPE_STYLE TypeRamp[LNT_TYPE_COUNT] =
{
    { 12.0f, 16.0f, 400, LNT_OPTICAL_SMALL },
    { 14.0f, 20.0f, 400, LNT_OPTICAL_TEXT },
    { 14.0f, 20.0f, 600, LNT_OPTICAL_TEXT },
    { 18.0f, 24.0f, 400, LNT_OPTICAL_TEXT },
    { 18.0f, 24.0f, 600, LNT_OPTICAL_TEXT },
    { 20.0f, 28.0f, 600, LNT_OPTICAL_DISPLAY },
    { 28.0f, 36.0f, 600, LNT_OPTICAL_DISPLAY },
    { 40.0f, 52.0f, 600, LNT_OPTICAL_DISPLAY },
    { 68.0f, 92.0f, 600, LNT_OPTICAL_DISPLAY },
};

/* Source: learn.microsoft.com/windows/apps/design/motion/timing-and-easing and WinUI ControlFastOutSlowInKeySpline */
const LNT_BEZIER Easing[LNT_EASING_COUNT] =
{
    { 0.0f, 0.0f, 1.0f, 1.0f },
    { 0.0f, 0.0f, 0.0f, 1.0f },
    { 1.0f, 0.0f, 1.0f, 1.0f },
};

float
Bezier(float A, float B, float T)
{
    const float U = 1.0f - T;

    return 3.0f * U * U * T * A + 3.0f * U * T * T * B + T * T * T;
}

uint32_t
WithAlpha(uint32_t Argb, uint8_t Alpha)
{
    const uint32_t Scaled = ((Argb >> 24) * Alpha + 127) / 255;

    return (Scaled << 24) | (Argb & 0x00FFFFFF);
}

}

extern "C" uint32_t LNTAPI
LntFluentResolveColor(LNT_THEME Theme, LNT_COLOR_ID Id, const LNT_FLUENT_CONTEXT *Context)
{
    assert(Context != NULL);
    if ((unsigned)Theme >= LNT_THEME_COUNT || (unsigned)Id >= LNT_COLOR_COUNT || Context == NULL)
        return 0;

    const TokenValue &Token = ColorTokens[Id].Theme[Theme];
    switch (Token.Kind)
    {
        case TokenLiteral:
            return Token.Value;
        case TokenAccent:
            assert(Token.Value < LNT_ACCENT_SHADE_COUNT);
            return WithAlpha(0xFF000000 | Context->Accent.Shade[Token.Value], Token.Alpha);
        case TokenSystem:
            assert(Token.Value < LNT_SYSTEM_COLOR_COUNT);
            return 0xFF000000 | (Context->SystemColor[Token.Value] & 0x00FFFFFF);
    }
    assert(!"unknown token kind");
    return 0;
}

extern "C" const char *LNTAPI
LntFluentColorName(LNT_COLOR_ID Id)
{
    return (unsigned)Id < LNT_COLOR_COUNT ? ColorTokens[Id].Name : NULL;
}

extern "C" int LNTAPI
LntFluentParseAccentPalette(const uint8_t *Data, size_t Size, LNT_ACCENT_PALETTE *Palette)
{
    assert(Palette != NULL);
    if (Data == NULL || Palette == NULL || Size != 32)
        return 0;
    for (unsigned Shade = 0; Shade < LNT_ACCENT_SHADE_COUNT; Shade++)
    {
        const uint8_t *Entry = Data + Shade * 4;

        Palette->Shade[Shade] = 0xFF000000u | ((uint32_t)Entry[0] << 16) | ((uint32_t)Entry[1] << 8) | Entry[2];
    }
    return 1;
}

extern "C" void LNTAPI
LntFluentDefaultAccentPalette(LNT_ACCENT_PALETTE *Palette)
{
    assert(Palette != NULL);
    *Palette = DefaultAccent;
}

extern "C" const LNT_TYPE_STYLE *LNTAPI
LntFluentTypeStyle(LNT_TYPE_RAMP Ramp)
{
    return (unsigned)Ramp < LNT_TYPE_COUNT ? &TypeRamp[Ramp] : NULL;
}

extern "C" const LNT_BEZIER *LNTAPI
LntFluentEasingCurve(LNT_EASING Curve)
{
    return (unsigned)Curve < LNT_EASING_COUNT ? &Easing[Curve] : NULL;
}

extern "C" float LNTAPI
LntFluentEvaluateEasing(LNT_EASING Curve, float Progress)
{
    const LNT_BEZIER *Points = LntFluentEasingCurve(Curve);
    float Low = 0.0f, High = 1.0f, T = Progress;

    if (Points == NULL)
        return Progress;
    if (!(Progress > 0.0f))
        return 0.0f;
    if (Progress >= 1.0f)
        return 1.0f;
    for (int Step = 0; Step < 48; Step++)
    {
        T = (Low + High) * 0.5f;
        if (Bezier(Points->X1, Points->X2, T) < Progress)
            Low = T;
        else
            High = T;
    }
    T = (Low + High) * 0.5f;
    assert(T >= 0.0f && T <= 1.0f);
    return Bezier(Points->Y1, Points->Y2, T);
}
