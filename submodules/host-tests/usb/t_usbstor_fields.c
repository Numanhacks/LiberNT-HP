/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB storage INQUIRY and serial string fields trim NUL and space padding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbstor/fields.c"
#include <hostrt.h>

static char Buffer[32];

static void CheckTrimmed(const char *Name, const UCHAR *Field, ULONG MaxLength, const char *Expected, ULONG ExpectedLength)
{
    ULONG Length, Index;

    for (Index = 0; Index < sizeof(Buffer); Index++)
        Buffer[Index] = 0x7F;

    Length = USBSTOR_CopyFieldTrimmed((PUCHAR)Field, Buffer, MaxLength);
    HOST_CHECK_MSG(Length == ExpectedLength, "%s: trimmed length %lu, expected %lu", Name, Length, ExpectedLength);
    if (Length != ExpectedLength)
        return;
    for (Index = 0; Index < ExpectedLength; Index++)
    {
        HOST_CHECK_MSG(Buffer[Index] == Expected[Index], "%s: byte %lu is '%c', expected '%c'", Name, Index, Buffer[Index], Expected[Index]);
    }
}

int main(void)
{
    static const UCHAR KesuNul[8] = { 'K', 'E', 'S', 'U', 0, 0, 0, 0 };
    static const UCHAR KesuSpace[8] = { 'K', 'E', 'S', 'U', ' ', ' ', ' ', ' ' };
    static const UCHAR Product[16] = { 'U', 'S', 'B', ' ', '3', '.', '0', ' ', 0, 0, 0, 0, 0, 0, 0, 0 };
    static const UCHAR AllPadding[4] = { 0, ' ', 0, ' ' };
    struct
    {
        UCHAR bLength;
        UCHAR bDescriptorType;
        WCHAR bString[12];
    } SerialData;
    PUSB_STRING_DESCRIPTOR Serial = (PUSB_STRING_DESCRIPTOR)&SerialData;
    static const WCHAR SerialText[12] = { '0', '0', '0', '0', '0', '0', '1', '2', 'B', 'A', '7', '8' };
    ULONG Index;

    CheckTrimmed("NUL padded vendor", KesuNul, sizeof(KesuNul), "KESU", 4);
    CheckTrimmed("space padded vendor", KesuSpace, sizeof(KesuSpace), "KESU", 4);
    CheckTrimmed("NUL padded product", Product, sizeof(Product), "USB_3.0", 7);
    CheckTrimmed("all padding", AllPadding, sizeof(AllPadding), "", 0);

    HOST_CHECK_MSG(USBSTOR_GetFieldLength((PUCHAR)KesuSpace, sizeof(KesuSpace)) == 4,
                   "space padded vendor field length %lu, expected 4",
                   USBSTOR_GetFieldLength((PUCHAR)KesuSpace, sizeof(KesuSpace)));
    HOST_CHECK_MSG(USBSTOR_GetFieldLength((PUCHAR)Product, sizeof(Product)) == 7,
                   "product field length %lu, expected 7",
                   USBSTOR_GetFieldLength((PUCHAR)Product, sizeof(Product)));
    HOST_CHECK_MSG(USBSTOR_GetFieldLength((PUCHAR)AllPadding, sizeof(AllPadding)) == 0,
                   "all padding field length %lu, expected 0",
                   USBSTOR_GetFieldLength((PUCHAR)AllPadding, sizeof(AllPadding)));

    SerialData.bLength = sizeof(USB_COMMON_DESCRIPTOR) + 12 * sizeof(WCHAR);
    SerialData.bDescriptorType = USB_STRING_DESCRIPTOR_TYPE;
    for (Index = 0; Index < 12; Index++)
        SerialData.bString[Index] = SerialText[Index];
    HOST_CHECK_MSG(USBSTOR_GetSerialFieldLength(Serial) == 12,
                   "unterminated serial length %lu, expected 12",
                   USBSTOR_GetSerialFieldLength(Serial));

    SerialData.bLength = sizeof(USB_COMMON_DESCRIPTOR) + 12 * sizeof(WCHAR);
    for (Index = 4; Index < 12; Index++)
        SerialData.bString[Index] = (Index & 1) ? L' ' : L'\0';
    HOST_CHECK_MSG(USBSTOR_GetSerialFieldLength(Serial) == 4,
                   "padded serial length %lu, expected 4",
                   USBSTOR_GetSerialFieldLength(Serial));

    SerialData.bLength = sizeof(USB_COMMON_DESCRIPTOR);
    HOST_CHECK_MSG(USBSTOR_GetSerialFieldLength(Serial) == 0, "empty serial descriptor has a length");

    return HOST_CHECK_DONE();
}
