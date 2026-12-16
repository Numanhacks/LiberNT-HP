/*
 * PROJECT:     LiberNT UI framework
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LntUI public API: retained element tree, layout, input, animation and composition windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <lnt/lntfluent.h>

#ifndef _HRESULT_DEFINED
#define _HRESULT_DEFINED
typedef long HRESULT;
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define LNTUI_API_VERSION 1

typedef struct _LNT_ELEMENT LNT_ELEMENT;
typedef struct _LNT_WINDOW LNT_WINDOW;

typedef struct _LNT_POINT
{
    float X, Y;
} LNT_POINT;

typedef struct _LNT_SIZE
{
    float Width, Height;
} LNT_SIZE;

typedef struct _LNT_RECT
{
    float X, Y, Width, Height;
} LNT_RECT;

typedef struct _LNT_THICKNESS
{
    float Left, Top, Right, Bottom;
} LNT_THICKNESS;

typedef enum _LNT_ELEMENT_KIND
{
    LNT_KIND_BORDER = 1,
    LNT_KIND_STACK_PANEL,
    LNT_KIND_GRID,
    LNT_KIND_CANVAS,
    LNT_KIND_WRAP_PANEL,
    LNT_KIND_SCROLL_VIEWER,
    LNT_KIND_TEXT,
    LNT_KIND_ICON,
    LNT_KIND_CUSTOM,
    LNT_KIND_BUTTON = 100,
    LNT_KIND_ACCENT_BUTTON,
    LNT_KIND_TOGGLE_BUTTON,
    LNT_KIND_HYPERLINK_BUTTON,
    LNT_KIND_REPEAT_BUTTON,
    LNT_KIND_TOGGLE_SWITCH,
    LNT_KIND_CHECK_BOX,
    LNT_KIND_RADIO_BUTTON,
    LNT_KIND_SLIDER,
    LNT_KIND_TEXT_BOX,
    LNT_KIND_PASSWORD_BOX,
    LNT_KIND_AUTO_SUGGEST_BOX,
    LNT_KIND_NUMBER_BOX,
    LNT_KIND_COMBO_BOX,
    LNT_KIND_DROP_DOWN_BUTTON,
    LNT_KIND_SPLIT_BUTTON,
    LNT_KIND_LIST_VIEW,
    LNT_KIND_GRID_VIEW,
    LNT_KIND_TREE_VIEW,
    LNT_KIND_PROGRESS_BAR,
    LNT_KIND_PROGRESS_RING,
    LNT_KIND_INFO_BAR,
    LNT_KIND_TOOL_TIP,
    LNT_KIND_TEACHING_TIP,
    LNT_KIND_FLYOUT,
    LNT_KIND_MENU_FLYOUT,
    LNT_KIND_MENU_FLYOUT_ITEM,
    LNT_KIND_MENU_FLYOUT_SEPARATOR,
    LNT_KIND_MENU_FLYOUT_SUB_ITEM,
    LNT_KIND_CONTENT_DIALOG,
    LNT_KIND_NAVIGATION_VIEW,
    LNT_KIND_NAVIGATION_VIEW_ITEM,
    LNT_KIND_BREADCRUMB_BAR,
    LNT_KIND_TAB_VIEW,
    LNT_KIND_EXPANDER,
    LNT_KIND_SETTINGS_CARD,
    LNT_KIND_SETTINGS_EXPANDER,
    LNT_KIND_CALENDAR_VIEW,
    LNT_KIND_PERSON_PICTURE
} LNT_ELEMENT_KIND;

typedef enum _LNT_PROPERTY
{
    LNT_PROP_WIDTH = 1,
    LNT_PROP_HEIGHT,
    LNT_PROP_MIN_WIDTH,
    LNT_PROP_MIN_HEIGHT,
    LNT_PROP_MAX_WIDTH,
    LNT_PROP_MAX_HEIGHT,
    LNT_PROP_MARGIN,
    LNT_PROP_PADDING,
    LNT_PROP_HORIZONTAL_ALIGNMENT,
    LNT_PROP_VERTICAL_ALIGNMENT,
    LNT_PROP_VISIBILITY,
    LNT_PROP_OPACITY,
    LNT_PROP_OFFSET_X,
    LNT_PROP_OFFSET_Y,
    LNT_PROP_SCALE,
    LNT_PROP_CLIP_TO_BOUNDS,
    LNT_PROP_IS_HIT_TEST_VISIBLE,
    LNT_PROP_IS_ENABLED,
    LNT_PROP_IS_TAB_STOP,
    LNT_PROP_CORNER_RADIUS,
    LNT_PROP_BACKGROUND,
    LNT_PROP_BORDER_BRUSH,
    LNT_PROP_BORDER_THICKNESS,
    LNT_PROP_FOREGROUND,
    LNT_PROP_ORIENTATION,
    LNT_PROP_SPACING,
    LNT_PROP_GRID_ROW,
    LNT_PROP_GRID_COLUMN,
    LNT_PROP_GRID_ROW_SPAN,
    LNT_PROP_GRID_COLUMN_SPAN,
    LNT_PROP_CANVAS_LEFT,
    LNT_PROP_CANVAS_TOP,
    LNT_PROP_TEXT,
    LNT_PROP_TYPE_STYLE,
    LNT_PROP_TEXT_WRAPPING,
    LNT_PROP_TEXT_ALIGNMENT,
    LNT_PROP_ICON_GLYPH,
    LNT_PROP_ICON_SIZE,
    LNT_PROP_AUTOMATION_NAME,
    LNT_PROP_AUTOMATION_ID,
    LNT_PROP_ACCESS_KEY,
    LNT_PROP_IS_CHECKED,
    LNT_PROP_VALUE,
    LNT_PROP_MINIMUM,
    LNT_PROP_MAXIMUM,
    LNT_PROP_HEADER,
    LNT_PROP_DESCRIPTION,
    LNT_PROP_IS_EXPANDED,
    LNT_PROP_SELECTED_INDEX,
    LNT_PROP_IS_INDETERMINATE,
    LNT_PROP_PLACEHOLDER_TEXT,
    LNT_PROP_SCROLL_OFFSET_X,
    LNT_PROP_SCROLL_OFFSET_Y,
    LNT_PROP_CONTENT_WIDTH,
    LNT_PROP_CONTENT_HEIGHT,
    LNT_PROP_COUNT
} LNT_PROPERTY;

typedef enum _LNT_VALUE_TYPE
{
    LNT_VALUE_NONE,
    LNT_VALUE_FLOAT,
    LNT_VALUE_INT,
    LNT_VALUE_THICKNESS,
    LNT_VALUE_COLOR,
    LNT_VALUE_TOKEN,
    LNT_VALUE_STRING
} LNT_VALUE_TYPE;

typedef struct _LNT_VALUE
{
    LNT_VALUE_TYPE Type;
    union
    {
        float Float;
        int32_t Int;
        LNT_THICKNESS Thickness;
        uint32_t Color;
        LNT_COLOR_ID Token;
        const wchar_t *String;
    };
} LNT_VALUE;

typedef enum _LNT_ALIGNMENT
{
    LNT_ALIGN_STRETCH,
    LNT_ALIGN_START,
    LNT_ALIGN_CENTER,
    LNT_ALIGN_END
} LNT_ALIGNMENT;

typedef enum _LNT_ORIENTATION
{
    LNT_ORIENTATION_VERTICAL,
    LNT_ORIENTATION_HORIZONTAL
} LNT_ORIENTATION;

typedef enum _LNT_VISIBILITY
{
    LNT_VISIBLE,
    LNT_COLLAPSED
} LNT_VISIBILITY;

typedef enum _LNT_GRID_UNIT
{
    LNT_GRID_AUTO,
    LNT_GRID_PIXEL,
    LNT_GRID_STAR
} LNT_GRID_UNIT;

typedef struct _LNT_GRID_LENGTH
{
    float Value;
    LNT_GRID_UNIT Unit;
} LNT_GRID_LENGTH;

typedef enum _LNT_VISUAL_STATE
{
    LNT_STATE_NORMAL,
    LNT_STATE_POINTER_OVER,
    LNT_STATE_PRESSED,
    LNT_STATE_DISABLED
} LNT_VISUAL_STATE;

typedef enum _LNT_EVENT
{
    LNT_EVENT_POINTER_ENTERED = 1,
    LNT_EVENT_POINTER_EXITED,
    LNT_EVENT_POINTER_PRESSED,
    LNT_EVENT_POINTER_RELEASED,
    LNT_EVENT_POINTER_MOVED,
    LNT_EVENT_POINTER_WHEEL,
    LNT_EVENT_CLICK,
    LNT_EVENT_KEY_DOWN,
    LNT_EVENT_KEY_UP,
    LNT_EVENT_GOT_FOCUS,
    LNT_EVENT_LOST_FOCUS,
    LNT_EVENT_TOGGLED,
    LNT_EVENT_VALUE_CHANGED,
    LNT_EVENT_SELECTION_CHANGED,
    LNT_EVENT_TEXT_CHANGED,
    LNT_EVENT_EXPANDED,
    LNT_EVENT_COLLAPSED,
    LNT_EVENT_CLOSED,
    LNT_EVENT_COUNT
} LNT_EVENT;

typedef enum _LNT_POINTER_KIND
{
    LNT_POINTER_MOUSE,
    LNT_POINTER_TOUCH,
    LNT_POINTER_PEN
} LNT_POINTER_KIND;

typedef enum _LNT_POINTER_ACTION
{
    LNT_POINTER_MOVE,
    LNT_POINTER_DOWN,
    LNT_POINTER_UP,
    LNT_POINTER_LEAVE,
    LNT_POINTER_CANCEL,
    LNT_POINTER_WHEEL
} LNT_POINTER_ACTION;

#define LNT_BUTTON_PRIMARY   0x1
#define LNT_BUTTON_SECONDARY 0x2
#define LNT_BUTTON_MIDDLE    0x4

#define LNT_MODIFIER_SHIFT   0x1
#define LNT_MODIFIER_CONTROL 0x2
#define LNT_MODIFIER_ALT     0x4

#define LNT_KEY_TAB    0x09
#define LNT_KEY_ENTER  0x0D
#define LNT_KEY_ESCAPE 0x1B
#define LNT_KEY_SPACE  0x20
#define LNT_KEY_LEFT   0x25
#define LNT_KEY_UP     0x26
#define LNT_KEY_RIGHT  0x27
#define LNT_KEY_DOWN   0x28

typedef struct _LNT_EVENT_ARGS
{
    LNT_EVENT Event;
    LNT_ELEMENT *Source;
    LNT_POINT Position;
    LNT_POINTER_KIND PointerKind;
    uint32_t Buttons;
    uint32_t Key;
    uint32_t Modifiers;
    float WheelDelta;
    int32_t Handled;
} LNT_EVENT_ARGS;

typedef void (LNTAPI *LNT_EVENT_HANDLER)(LNT_ELEMENT *Element, LNT_EVENT_ARGS *Args, void *Context);

typedef struct _LNT_DRAW_ARGS
{
    void *DeviceContext;
    LNT_RECT Bounds;
    LNT_THEME Theme;
} LNT_DRAW_ARGS;

typedef void (LNTAPI *LNT_DRAW_HANDLER)(LNT_ELEMENT *Element, const LNT_DRAW_ARGS *Args, void *Context);

typedef struct _LNT_CLOCK
{
    uint64_t (LNTAPI *NowMicroseconds)(void *Context);
    void *Context;
} LNT_CLOCK;

typedef enum _LNT_BACKDROP
{
    LNT_BACKDROP_NONE,
    LNT_BACKDROP_MICA,
    LNT_BACKDROP_ACRYLIC,
    LNT_BACKDROP_MICA_ALT
} LNT_BACKDROP;

#define LNT_WINDOW_POPUP      0x1
#define LNT_WINDOW_TOPMOST    0x2
#define LNT_WINDOW_TOOL       0x4
#define LNT_WINDOW_NO_ACTIVATE 0x8
#define LNT_WINDOW_SYSTEM_THEME 0x10
#define LNT_WINDOW_FORCE_SOFTWARE 0x20

typedef struct _LNT_WINDOW_DESC
{
    uint32_t Size;
    const wchar_t *Title;
    LNT_RECT Bounds;
    uint32_t Flags;
    LNT_BACKDROP Backdrop;
    void *Owner;
} LNT_WINDOW_DESC;

uint32_t LNTAPI LntUiGetApiVersion(void);

HRESULT LNTAPI LntUiCreateElement(LNT_ELEMENT_KIND Kind, LNT_ELEMENT **Element);
uint32_t LNTAPI LntUiElementAddRef(LNT_ELEMENT *Element);
uint32_t LNTAPI LntUiElementRelease(LNT_ELEMENT *Element);
LNT_ELEMENT_KIND LNTAPI LntUiElementGetKind(LNT_ELEMENT *Element);

HRESULT LNTAPI LntUiElementInsertChild(LNT_ELEMENT *Parent, LNT_ELEMENT *Child, uint32_t Index);
HRESULT LNTAPI LntUiElementRemoveChild(LNT_ELEMENT *Parent, LNT_ELEMENT *Child);
LNT_ELEMENT *LNTAPI LntUiElementGetParent(LNT_ELEMENT *Element);
uint32_t LNTAPI LntUiElementGetChildCount(LNT_ELEMENT *Element);
LNT_ELEMENT *LNTAPI LntUiElementGetChild(LNT_ELEMENT *Element, uint32_t Index);

HRESULT LNTAPI LntUiElementSetProperty(LNT_ELEMENT *Element, LNT_PROPERTY Property, const LNT_VALUE *Value);
HRESULT LNTAPI LntUiElementGetProperty(LNT_ELEMENT *Element, LNT_PROPERTY Property, LNT_VALUE *Value);
HRESULT LNTAPI LntUiElementClearProperty(LNT_ELEMENT *Element, LNT_PROPERTY Property);

HRESULT LNTAPI LntUiGridAddRow(LNT_ELEMENT *Grid, LNT_GRID_LENGTH Length);
HRESULT LNTAPI LntUiGridAddColumn(LNT_ELEMENT *Grid, LNT_GRID_LENGTH Length);

HRESULT LNTAPI LntUiElementSetHandler(LNT_ELEMENT *Element, LNT_EVENT Event, LNT_EVENT_HANDLER Handler, void *Context);
HRESULT LNTAPI LntUiElementSetDrawHandler(LNT_ELEMENT *Element, LNT_DRAW_HANDLER Handler, void *Context);
LNT_VISUAL_STATE LNTAPI LntUiElementGetVisualState(LNT_ELEMENT *Element);

void LNTAPI LntUiElementInvalidateMeasure(LNT_ELEMENT *Element);
void LNTAPI LntUiElementInvalidateVisual(LNT_ELEMENT *Element);
int LNTAPI LntUiUpdateLayout(LNT_ELEMENT *Root, LNT_SIZE Available);
LNT_SIZE LNTAPI LntUiElementGetDesiredSize(LNT_ELEMENT *Element);
LNT_RECT LNTAPI LntUiElementGetLayoutRect(LNT_ELEMENT *Element);
LNT_RECT LNTAPI LntUiElementGetBoundsInRoot(LNT_ELEMENT *Element);
LNT_ELEMENT *LNTAPI LntUiHitTest(LNT_ELEMENT *Root, LNT_POINT Point);

HRESULT LNTAPI LntUiDispatchPointer(LNT_ELEMENT *Root, LNT_POINTER_ACTION Action, LNT_POINTER_KIND Kind, LNT_POINT Point,
                                   uint32_t Buttons, float WheelDelta);
HRESULT LNTAPI LntUiDispatchKey(LNT_ELEMENT *Root, uint32_t Key, int32_t Down, uint32_t Modifiers);
HRESULT LNTAPI LntUiSetFocus(LNT_ELEMENT *Element);
LNT_ELEMENT *LNTAPI LntUiGetFocus(LNT_ELEMENT *Root);
HRESULT LNTAPI LntUiMoveFocus(LNT_ELEMENT *Root, int32_t Forward);

void LNTAPI LntUiSetClock(const LNT_CLOCK *Clock);
uint64_t LNTAPI LntUiNow(void);
HRESULT LNTAPI LntUiElementAnimate(LNT_ELEMENT *Element, LNT_PROPERTY Property, float To, uint32_t DurationMs,
                                  LNT_EASING Easing);
float LNTAPI LntUiElementGetAnimatedValue(LNT_ELEMENT *Element, LNT_PROPERTY Property);
int LNTAPI LntUiElementIsAnimating(LNT_ELEMENT *Element);

HRESULT LNTAPI LntUiCreateWindow(const LNT_WINDOW_DESC *Desc, LNT_WINDOW **Window);
void LNTAPI LntUiDestroyWindow(LNT_WINDOW *Window);
HRESULT LNTAPI LntUiWindowSetRoot(LNT_WINDOW *Window, LNT_ELEMENT *Root);
HRESULT LNTAPI LntUiWindowShow(LNT_WINDOW *Window, int32_t Show);
HRESULT LNTAPI LntUiWindowSetBounds(LNT_WINDOW *Window, const LNT_RECT *Bounds);
HRESULT LNTAPI LntUiWindowSetBackdrop(LNT_WINDOW *Window, LNT_BACKDROP Backdrop);
void *LNTAPI LntUiWindowGetHwnd(LNT_WINDOW *Window);
float LNTAPI LntUiWindowGetScale(LNT_WINDOW *Window);
int32_t LNTAPI LntUiWindowIsSoftware(LNT_WINDOW *Window);
HRESULT LNTAPI LntUiRunMessageLoop(void);

#ifdef __cplusplus
}

namespace lnt
{

inline LNT_VALUE
FloatValue(float Value)
{
    LNT_VALUE Result;
    Result.Type = LNT_VALUE_FLOAT;
    Result.Float = Value;
    return Result;
}

inline LNT_VALUE
IntValue(int32_t Value)
{
    LNT_VALUE Result;
    Result.Type = LNT_VALUE_INT;
    Result.Int = Value;
    return Result;
}

inline LNT_VALUE
ThicknessValue(float Left, float Top, float Right, float Bottom)
{
    LNT_VALUE Result;
    Result.Type = LNT_VALUE_THICKNESS;
    Result.Thickness.Left = Left;
    Result.Thickness.Top = Top;
    Result.Thickness.Right = Right;
    Result.Thickness.Bottom = Bottom;
    return Result;
}

inline LNT_VALUE
ColorValue(uint32_t Argb)
{
    LNT_VALUE Result;
    Result.Type = LNT_VALUE_COLOR;
    Result.Color = Argb;
    return Result;
}

inline LNT_VALUE
TokenValue(LNT_COLOR_ID Token)
{
    LNT_VALUE Result;
    Result.Type = LNT_VALUE_TOKEN;
    Result.Token = Token;
    return Result;
}

inline LNT_VALUE
StringValue(const wchar_t *Value)
{
    LNT_VALUE Result;
    Result.Type = LNT_VALUE_STRING;
    Result.String = Value;
    return Result;
}

class Element
{
public:
    Element() : m_Element(NULL) {}
    explicit Element(LNT_ELEMENT_KIND Kind) : m_Element(NULL) { LntUiCreateElement(Kind, &m_Element); }
    Element(const Element &Other) : m_Element(Other.m_Element) { if (m_Element) LntUiElementAddRef(m_Element); }
    ~Element() { if (m_Element) LntUiElementRelease(m_Element); }
    Element &operator=(const Element &Other)
    {
        if (Other.m_Element)
            LntUiElementAddRef(Other.m_Element);
        if (m_Element)
            LntUiElementRelease(m_Element);
        m_Element = Other.m_Element;
        return *this;
    }
    LNT_ELEMENT *Get() const { return m_Element; }
    explicit operator bool() const { return m_Element != NULL; }
    Element &Set(LNT_PROPERTY Property, const LNT_VALUE &Value)
    {
        LntUiElementSetProperty(m_Element, Property, &Value);
        return *this;
    }
    Element &Set(LNT_PROPERTY Property, float Value) { return Set(Property, FloatValue(Value)); }
    Element &Set(LNT_PROPERTY Property, int32_t Value) { return Set(Property, IntValue(Value)); }
    Element &Set(LNT_PROPERTY Property, const wchar_t *Value) { return Set(Property, StringValue(Value)); }
    Element &Append(const Element &Child)
    {
        LntUiElementInsertChild(m_Element, Child.m_Element, LntUiElementGetChildCount(m_Element));
        return *this;
    }
    Element &On(LNT_EVENT Event, LNT_EVENT_HANDLER Handler, void *Context)
    {
        LntUiElementSetHandler(m_Element, Event, Handler, Context);
        return *this;
    }

private:
    LNT_ELEMENT *m_Element;
};

}
#endif
