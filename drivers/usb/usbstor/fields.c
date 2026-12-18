/*
 * PROJECT:     LiberNT USB Storage Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     INQUIRY field and USB serial descriptor length helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbstor.h"

ULONG
USBSTOR_CopyFieldTrimmed(
    IN PUCHAR Name,
    OUT PCHAR Buffer,
    IN ULONG MaxLength)
{
    ULONG First, Last, Index;

    for (First = 0; First < MaxLength && Name[First] <= ' '; First++);
    for (Last = MaxLength; Last > First && Name[Last - 1] <= ' '; Last--);

    for (Index = 0; Index < Last - First; Index++)
    {
        UCHAR Character = Name[First + Index];

        if (Character <= ' ' || Character >= 0x7F /* last printable ascii character */ || Character == ',')
        {
            // convert to underscore
            Buffer[Index] = '_';
        }
        else
        {
            // just copy character
            Buffer[Index] = Character;
        }
    }

    return Last - First;
}

ULONG
USBSTOR_GetFieldLength(
    IN PUCHAR Name,
    IN ULONG MaxLength)
{
    // trim white space and NUL padding from the end of the field
    while (MaxLength > 0 && Name[MaxLength - 1] <= ' ')
        MaxLength--;

    return MaxLength;
}

ULONG
USBSTOR_GetSerialFieldLength(
    IN PUSB_STRING_DESCRIPTOR SerialNumber)
{
    ULONG Length;

    if (!SerialNumber || SerialNumber->bLength <= sizeof(USB_COMMON_DESCRIPTOR))
        return 0;

    // the string descriptor is not NUL terminated; use bLength
    Length = (SerialNumber->bLength - sizeof(USB_COMMON_DESCRIPTOR)) / sizeof(WCHAR);
    while (Length > 0 && SerialNumber->bString[Length - 1] <= L' ')
        Length--;

    return Length;
}
