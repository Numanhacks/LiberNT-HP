/*
 * PROJECT:     LiberNT AMD FCH DesignWare UART driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SerCx2 controller driver for AMD FCH DesignWare MMIO UARTs (AMDI0020/AMDI0022)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <SerCx.h>
#include <reshub.h>

#define NDEBUG
#include <debug.h>

#define AMDUART_TAG                 'rUdA'
#define AMDUART_MIN_SIZE            0x100
#define AMDUART_CLOCK_HZ            48000000UL
#define AMDUART_DEFAULT_FIFO_DEPTH  16
#define AMDUART_MAX_FIFO_DEPTH      256
#define AMDUART_RX_RING_SIZE        4096
#define AMDUART_DEFAULT_BAUD        115200
#define AMDUART_MAX_ISR_LOOPS       64

/* Standard 16550 / DesignWare APB UART 32-bit-stride MMIO register offsets */
#define AMDUART_RBR                 0x00
#define AMDUART_THR                 0x00
#define AMDUART_DLL                 0x00
#define AMDUART_IER                 0x04
#define AMDUART_DLH                 0x04
#define AMDUART_IIR                 0x08
#define AMDUART_FCR                 0x08
#define AMDUART_LCR                 0x0C
#define AMDUART_MCR                 0x10
#define AMDUART_LSR                 0x14
#define AMDUART_MSR                 0x18
#define AMDUART_USR                 0x7C
#define AMDUART_CPR                 0xF4

#define AMDUART_IER_RDI             0x01
#define AMDUART_IER_THRI            0x02
#define AMDUART_IER_RLSI            0x04
#define AMDUART_IER_RX              (AMDUART_IER_RDI | AMDUART_IER_RLSI)

#define AMDUART_IIR_IID_MASK        0x0F
#define AMDUART_IIR_MODEM           0x00
#define AMDUART_IIR_NO_INT          0x01
#define AMDUART_IIR_THRE            0x02
#define AMDUART_IIR_RDI             0x04
#define AMDUART_IIR_RLSI            0x06
#define AMDUART_IIR_BUSY            0x07
#define AMDUART_IIR_CTI             0x0C

#define AMDUART_FCR_ENABLE          0x01
#define AMDUART_FCR_CLEAR_RX        0x02
#define AMDUART_FCR_CLEAR_TX        0x04
#define AMDUART_FCR_RX_TRIG4        0x40

#define AMDUART_LCR_WLEN_MASK       0x03
#define AMDUART_LCR_STOP            0x04
#define AMDUART_LCR_PARITY          0x08
#define AMDUART_LCR_EVEN            0x10
#define AMDUART_LCR_STICK           0x20
#define AMDUART_LCR_BREAK           0x40
#define AMDUART_LCR_DLAB            0x80

#define AMDUART_MCR_DTR             0x01
#define AMDUART_MCR_RTS             0x02
#define AMDUART_MCR_OUT2            0x08
#define AMDUART_MCR_AFE             0x20

#define AMDUART_LSR_DR              0x01
#define AMDUART_LSR_THRE            0x20
#define AMDUART_LSR_TEMT            0x40

#define AMDUART_USR_BUSY            0x01

#define AMDUART_CPR_FIFO_MODE_SHIFT 16
#define AMDUART_CPR_FIFO_MODE_MASK  0xFF

typedef struct _AMDUART
{
    WDFDEVICE Device;
    PUCHAR Base;
    ULONG Length;
    ULONG64 PhysicalBase;
    WDFINTERRUPT Interrupt;
    SERCX2PIORECEIVE PioReceive;
    SERCX2PIOTRANSMIT PioTransmit;
    WDFTIMER DrainTimer;
    ULONG ClockHz;
    ULONG FifoDepth;
    ULONG BaudRate;
    SERIAL_LINE_CONTROL LineControl;
    SERIAL_HANDFLOW HandFlow;
    SERIAL_CHARS Chars;
    UCHAR Ier;
    UCHAR Mcr;
    UCHAR Lcr;
    BOOLEAN RxPending;
    BOOLEAN RxNotify;
    BOOLEAN TxPending;
    BOOLEAN Draining;
    ULONG RxHead;
    ULONG RxCount;
    UCHAR RxRing[AMDUART_RX_RING_SIZE];
} AMDUART, *PAMDUART;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(AMDUART, AmdUartGetContext)

typedef struct _AMDUART_PIO
{
    PAMDUART Uart;
} AMDUART_PIO, *PAMDUART_PIO;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(AMDUART_PIO, AmdUartGetPio)

#pragma pack(push, 1)
typedef struct _AMDUART_ACPI_UART_DESCRIPTOR
{
    UCHAR Tag;
    USHORT Length;
    UCHAR RevisionId;
    UCHAR ResourceSourceIndex;
    UCHAR SerialBusType;
    UCHAR GeneralFlags;
    USHORT TypeSpecificFlags;
    UCHAR TypeSpecificRevisionId;
    USHORT TypeDataLength;
    ULONG BaudRate;
    USHORT RxFifoSize;
    USHORT TxFifoSize;
    UCHAR Parity;
    UCHAR SerialLinesEnabled;
} AMDUART_ACPI_UART_DESCRIPTOR, *PAMDUART_ACPI_UART_DESCRIPTOR;
#pragma pack(pop)

#define AMDUART_ACPI_SERIAL_BUS_TAG     0x8E
#define AMDUART_ACPI_SERIAL_BUS_UART    3

C_ASSERT(AMDUART_MIN_SIZE > AMDUART_CPR);
C_ASSERT(AMDUART_MIN_SIZE > AMDUART_USR);
C_ASSERT(sizeof(AMDUART_ACPI_UART_DESCRIPTOR) == 22);

static
UCHAR
AmdUartRead(
    _In_ PAMDUART Uart,
    _In_ ULONG Register)
{
    ASSERT(Uart != NULL);
    ASSERT(Uart->Base != NULL);
    ASSERT(Register + sizeof(ULONG) <= Uart->Length);

    return (UCHAR)READ_REGISTER_ULONG((PULONG)(Uart->Base + Register));
}

static
VOID
AmdUartWrite(
    _In_ PAMDUART Uart,
    _In_ ULONG Register,
    _In_ UCHAR Value)
{
    ASSERT(Uart != NULL);
    ASSERT(Uart->Base != NULL);
    ASSERT(Register + sizeof(ULONG) <= Uart->Length);

    WRITE_REGISTER_ULONG((PULONG)(Uart->Base + Register), Value);
}

static
VOID
AmdUartSetIer(
    _In_ PAMDUART Uart,
    _In_ UCHAR Set,
    _In_ UCHAR Clear)
{
    ASSERT(Uart != NULL);
    ASSERT(Uart->Interrupt != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->Ier = (UCHAR)((Uart->Ier & ~Clear) | Set);
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

/* Must be called with Uart->Interrupt lock held (or from ISR). */
static
VOID
AmdUartDrainRxLocked(
    _In_ PAMDUART Uart)
{
    ULONG Count;
    UCHAR Lsr;
    UCHAR Data;

    ASSERT(Uart != NULL);
    ASSERT(Uart->RxHead < AMDUART_RX_RING_SIZE);
    ASSERT(Uart->RxCount <= AMDUART_RX_RING_SIZE);

    for (Count = 0; Count < AMDUART_RX_RING_SIZE; Count++)
    {
        Lsr = AmdUartRead(Uart, AMDUART_LSR);
        if (Lsr == 0xFF || !(Lsr & AMDUART_LSR_DR))
            break;
        Data = AmdUartRead(Uart, AMDUART_RBR);
        if (Uart->RxCount < AMDUART_RX_RING_SIZE)
        {
            Uart->RxRing[(Uart->RxHead + Uart->RxCount) % AMDUART_RX_RING_SIZE] = Data;
            Uart->RxCount++;
        }
    }

    ASSERT(Uart->RxCount <= AMDUART_RX_RING_SIZE);
}

static
ULONG
AmdUartDetectFifoDepth(
    _In_ PAMDUART Uart)
{
    ULONG Cpr;
    ULONG FifoMode;

    ASSERT(Uart != NULL);
    ASSERT(Uart->Base != NULL);

    if (Uart->Length < AMDUART_CPR + sizeof(ULONG))
        return AMDUART_DEFAULT_FIFO_DEPTH;

    Cpr = READ_REGISTER_ULONG((PULONG)(Uart->Base + AMDUART_CPR));
    if (Cpr == MAXULONG)
        return AMDUART_DEFAULT_FIFO_DEPTH;

    FifoMode = (Cpr >> AMDUART_CPR_FIFO_MODE_SHIFT) & AMDUART_CPR_FIFO_MODE_MASK;
    if (FifoMode == 0 || (FifoMode * 16) > AMDUART_MAX_FIFO_DEPTH || (FifoMode & (FifoMode - 1)) != 0)
        return AMDUART_DEFAULT_FIFO_DEPTH;

    return FifoMode * 16;
}

static
NTSTATUS
AmdUartProgramLine(
    _In_ PAMDUART Uart,
    _In_ ULONG BaudRate,
    _In_ PSERIAL_LINE_CONTROL LineControl)
{
    ULONG Divisor;
    ULONG Actual;
    ULONG Spin;
    UCHAR Lcr;

    ASSERT(Uart != NULL);
    ASSERT(LineControl != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (!BaudRate || !Uart->ClockHz)
        return STATUS_INVALID_PARAMETER;

    Divisor = (Uart->ClockHz + 8 * BaudRate) / (16 * BaudRate);
    if (Divisor == 0)
        Divisor = 1;
    if (Divisor > 0xFFFF)
        return STATUS_NOT_SUPPORTED;

    Actual = Uart->ClockHz / (16 * Divisor);
    if (Divisor > 1 && (Actual > BaudRate ? Actual - BaudRate : BaudRate - Actual) > BaudRate / 33)
        return STATUS_NOT_SUPPORTED;

    if (LineControl->WordLength < 5 || LineControl->WordLength > 8 ||
        LineControl->StopBits > STOP_BITS_2 || LineControl->Parity > SPACE_PARITY ||
        (LineControl->StopBits == STOP_BITS_1_5 && LineControl->WordLength != 5))
        return STATUS_INVALID_PARAMETER;

    Lcr = (UCHAR)(LineControl->WordLength - 5);
    if (LineControl->StopBits != STOP_BIT_1)
        Lcr |= AMDUART_LCR_STOP;

    switch (LineControl->Parity)
    {
        case ODD_PARITY:   Lcr |= AMDUART_LCR_PARITY; break;
        case EVEN_PARITY:  Lcr |= AMDUART_LCR_PARITY | AMDUART_LCR_EVEN; break;
        case MARK_PARITY:  Lcr |= AMDUART_LCR_PARITY | AMDUART_LCR_STICK; break;
        case SPACE_PARITY: Lcr |= AMDUART_LCR_PARITY | AMDUART_LCR_EVEN | AMDUART_LCR_STICK; break;
        default: break;
    }

    WdfInterruptAcquireLock(Uart->Interrupt);
    Lcr |= Uart->Lcr & AMDUART_LCR_BREAK;
    for (Spin = 0; Spin < 100 && (AmdUartRead(Uart, AMDUART_USR) & AMDUART_USR_BUSY); Spin++)
        KeStallExecutionProcessor(1);

    AmdUartWrite(Uart, AMDUART_LCR, (UCHAR)(Lcr | AMDUART_LCR_DLAB));
    AmdUartWrite(Uart, AMDUART_DLL, (UCHAR)Divisor);
    AmdUartWrite(Uart, AMDUART_DLH, (UCHAR)(Divisor >> 8));
    AmdUartWrite(Uart, AMDUART_LCR, Lcr);
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    (VOID)AmdUartRead(Uart, AMDUART_USR);

    Uart->Lcr = Lcr;
    Uart->BaudRate = BaudRate;
    Uart->LineControl = *LineControl;
    WdfInterruptReleaseLock(Uart->Interrupt);

    return STATUS_SUCCESS;
}

static
VOID
AmdUartProgramHandFlow(
    _In_ PAMDUART Uart,
    _In_ PSERIAL_HANDFLOW HandFlow)
{
    UCHAR Mcr;

    ASSERT(Uart != NULL);
    ASSERT(HandFlow != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Mcr = Uart->Mcr & ~(AMDUART_MCR_AFE | AMDUART_MCR_RTS | AMDUART_MCR_DTR);

    if ((HandFlow->ControlHandShake & SERIAL_CTS_HANDSHAKE) &&
        (HandFlow->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_HANDSHAKE)
        Mcr |= AMDUART_MCR_AFE | AMDUART_MCR_RTS;
    else if ((HandFlow->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_CONTROL)
        Mcr |= AMDUART_MCR_RTS;

    if ((HandFlow->ControlHandShake & SERIAL_DTR_MASK) == SERIAL_DTR_CONTROL)
        Mcr |= AMDUART_MCR_DTR;

    Uart->Mcr = Mcr;
    Uart->HandFlow = *HandFlow;
    AmdUartWrite(Uart, AMDUART_MCR, Mcr);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
VOID
AmdUartResetHardware(
    _In_ PAMDUART Uart)
{
    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->Ier = 0;
    Uart->RxPending = FALSE;
    Uart->RxNotify = FALSE;
    Uart->TxPending = FALSE;
    Uart->RxHead = 0;
    Uart->RxCount = 0;
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    AmdUartWrite(Uart, AMDUART_FCR, AMDUART_FCR_ENABLE | AMDUART_FCR_CLEAR_RX | AMDUART_FCR_CLEAR_TX);
    AmdUartWrite(Uart, AMDUART_FCR, AMDUART_FCR_ENABLE | AMDUART_FCR_RX_TRIG4);
    (VOID)AmdUartRead(Uart, AMDUART_LSR);
    (VOID)AmdUartRead(Uart, AMDUART_RBR);
    (VOID)AmdUartRead(Uart, AMDUART_IIR);
    (VOID)AmdUartRead(Uart, AMDUART_MSR);
    (VOID)AmdUartRead(Uart, AMDUART_USR);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
NTSTATUS
AmdUartApplyDefaults(
    _In_ PAMDUART Uart)
{
    SERIAL_LINE_CONTROL LineControl = { STOP_BIT_1, NO_PARITY, 8 };
    SERIAL_HANDFLOW HandFlow;

    ASSERT(Uart != NULL);

    RtlZeroMemory(&HandFlow, sizeof(HandFlow));
    HandFlow.ControlHandShake = SERIAL_DTR_CONTROL;
    HandFlow.FlowReplace = SERIAL_RTS_CONTROL;
    AmdUartProgramHandFlow(Uart, &HandFlow);
    return AmdUartProgramLine(Uart, AMDUART_DEFAULT_BAUD, &LineControl);
}

static
NTSTATUS
AmdUartEvtApplyConfig(
    _In_ WDFDEVICE Device,
    _In_ PVOID ConnectionParameters)
{
    PAMDUART Uart = AmdUartGetContext(Device);
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties = ConnectionParameters;
    PAMDUART_ACPI_UART_DESCRIPTOR Descriptor;
    SERIAL_LINE_CONTROL LineControl;
    SERIAL_HANDFLOW HandFlow;
    USHORT Flags;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (!Properties || Properties->PropertiesLength < sizeof(*Descriptor))
        return STATUS_INVALID_PARAMETER;

    Descriptor = (PAMDUART_ACPI_UART_DESCRIPTOR)Properties->ConnectionProperties;
    if (Descriptor->Tag != AMDUART_ACPI_SERIAL_BUS_TAG ||
        Descriptor->SerialBusType != AMDUART_ACPI_SERIAL_BUS_UART)
        return STATUS_NOT_SUPPORTED;

    Flags = Descriptor->TypeSpecificFlags;
    LineControl.WordLength = (UCHAR)(5 + ((Flags >> 4) & 7));
    LineControl.StopBits = ((Flags >> 2) & 3) == 3 ? STOP_BITS_2 :
                           (((Flags >> 2) & 3) == 2 ? STOP_BITS_1_5 : STOP_BIT_1);
    switch (Descriptor->Parity)
    {
        case 1:  LineControl.Parity = EVEN_PARITY; break;
        case 2:  LineControl.Parity = ODD_PARITY; break;
        case 3:  LineControl.Parity = MARK_PARITY; break;
        case 4:  LineControl.Parity = SPACE_PARITY; break;
        default: LineControl.Parity = NO_PARITY; break;
    }

    RtlZeroMemory(&HandFlow, sizeof(HandFlow));
    if ((Flags & 3) == 1)
    {
        HandFlow.ControlHandShake = SERIAL_CTS_HANDSHAKE;
        HandFlow.FlowReplace = SERIAL_RTS_HANDSHAKE;
    }
    else
    {
        HandFlow.FlowReplace = SERIAL_RTS_CONTROL;
    }

    AmdUartProgramHandFlow(Uart, &HandFlow);
    return AmdUartProgramLine(Uart,
                              Descriptor->BaudRate ? Descriptor->BaudRate : AMDUART_DEFAULT_BAUD,
                              &LineControl);
}

static
NTSTATUS
AmdUartEvtControl(
    _In_ WDFDEVICE Device,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    PAMDUART Uart = AmdUartGetContext(Device);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;
    PVOID Buffer;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    switch (IoControlCode)
    {
        case IOCTL_SERIAL_SET_BAUD_RATE:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                SERIAL_LINE_CONTROL LineControl;
                ULONG BaudRate = ((PSERIAL_BAUD_RATE)Buffer)->BaudRate;

                WdfInterruptAcquireLock(Uart->Interrupt);
                LineControl = Uart->LineControl;
                WdfInterruptReleaseLock(Uart->Interrupt);
                Status = AmdUartProgramLine(Uart, BaudRate, &LineControl);
            }
            break;

        case IOCTL_SERIAL_GET_BAUD_RATE:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                WdfInterruptAcquireLock(Uart->Interrupt);
                ((PSERIAL_BAUD_RATE)Buffer)->BaudRate = Uart->BaudRate;
                WdfInterruptReleaseLock(Uart->Interrupt);
                Information = sizeof(SERIAL_BAUD_RATE);
            }
            break;

        case IOCTL_SERIAL_SET_LINE_CONTROL:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                ULONG BaudRate;

                WdfInterruptAcquireLock(Uart->Interrupt);
                BaudRate = Uart->BaudRate;
                WdfInterruptReleaseLock(Uart->Interrupt);
                Status = AmdUartProgramLine(Uart, BaudRate, (PSERIAL_LINE_CONTROL)Buffer);
            }
            break;

        case IOCTL_SERIAL_GET_LINE_CONTROL:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                WdfInterruptAcquireLock(Uart->Interrupt);
                *(PSERIAL_LINE_CONTROL)Buffer = Uart->LineControl;
                WdfInterruptReleaseLock(Uart->Interrupt);
                Information = sizeof(SERIAL_LINE_CONTROL);
            }
            break;

        case IOCTL_SERIAL_SET_HANDFLOW:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_HANDFLOW), &Buffer, NULL);
            if (NT_SUCCESS(Status))
                AmdUartProgramHandFlow(Uart, (PSERIAL_HANDFLOW)Buffer);
            break;

        case IOCTL_SERIAL_GET_HANDFLOW:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_HANDFLOW), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                WdfInterruptAcquireLock(Uart->Interrupt);
                *(PSERIAL_HANDFLOW)Buffer = Uart->HandFlow;
                WdfInterruptReleaseLock(Uart->Interrupt);
                Information = sizeof(SERIAL_HANDFLOW);
            }
            break;

        case IOCTL_SERIAL_SET_CHARS:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_CHARS), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                WdfInterruptAcquireLock(Uart->Interrupt);
                Uart->Chars = *(PSERIAL_CHARS)Buffer;
                WdfInterruptReleaseLock(Uart->Interrupt);
            }
            break;

        case IOCTL_SERIAL_GET_CHARS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_CHARS), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                WdfInterruptAcquireLock(Uart->Interrupt);
                *(PSERIAL_CHARS)Buffer = Uart->Chars;
                WdfInterruptReleaseLock(Uart->Interrupt);
                Information = sizeof(SERIAL_CHARS);
            }
            break;

        case IOCTL_SERIAL_SET_DTR:
        case IOCTL_SERIAL_CLR_DTR:
        case IOCTL_SERIAL_SET_RTS:
        case IOCTL_SERIAL_CLR_RTS:
        {
            UCHAR Bit = (IoControlCode == IOCTL_SERIAL_SET_DTR || IoControlCode == IOCTL_SERIAL_CLR_DTR) ?
                        AMDUART_MCR_DTR : AMDUART_MCR_RTS;

            WdfInterruptAcquireLock(Uart->Interrupt);
            if (IoControlCode == IOCTL_SERIAL_SET_DTR || IoControlCode == IOCTL_SERIAL_SET_RTS)
                Uart->Mcr |= Bit;
            else
                Uart->Mcr &= ~Bit;
            AmdUartWrite(Uart, AMDUART_MCR, Uart->Mcr);
            WdfInterruptReleaseLock(Uart->Interrupt);
            break;
        }

        case IOCTL_SERIAL_GET_DTRRTS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                UCHAR Mcr;

                WdfInterruptAcquireLock(Uart->Interrupt);
                Mcr = Uart->Mcr;
                WdfInterruptReleaseLock(Uart->Interrupt);
                *(PULONG)Buffer = ((Mcr & AMDUART_MCR_DTR) ? SERIAL_DTR_STATE : 0) |
                                  ((Mcr & AMDUART_MCR_RTS) ? SERIAL_RTS_STATE : 0);
                Information = sizeof(ULONG);
            }
            break;

        case IOCTL_SERIAL_GET_MODEMSTATUS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                WdfInterruptAcquireLock(Uart->Interrupt);
                *(PULONG)Buffer = AmdUartRead(Uart, AMDUART_MSR);
                WdfInterruptReleaseLock(Uart->Interrupt);
                Information = sizeof(ULONG);
            }
            break;

        case IOCTL_SERIAL_SET_BREAK_ON:
        case IOCTL_SERIAL_SET_BREAK_OFF:
            WdfInterruptAcquireLock(Uart->Interrupt);
            if (IoControlCode == IOCTL_SERIAL_SET_BREAK_ON)
                Uart->Lcr |= AMDUART_LCR_BREAK;
            else
                Uart->Lcr &= ~AMDUART_LCR_BREAK;
            AmdUartWrite(Uart, AMDUART_LCR, Uart->Lcr);
            WdfInterruptReleaseLock(Uart->Interrupt);
            break;

        case IOCTL_SERIAL_GET_COMMSTATUS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_STATUS), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                RtlZeroMemory(Buffer, sizeof(SERIAL_STATUS));
                Information = sizeof(SERIAL_STATUS);
            }
            break;

        case IOCTL_SERIAL_GET_PROPERTIES:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_COMMPROP), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                PSERIAL_COMMPROP Properties = Buffer;

                ASSERT(Uart->FifoDepth >= AMDUART_DEFAULT_FIFO_DEPTH);

                RtlZeroMemory(Properties, sizeof(*Properties));
                Properties->PacketLength = sizeof(*Properties);
                Properties->PacketVersion = 2;
                Properties->ServiceMask = SERIAL_SP_SERIALCOMM;
                Properties->MaxTxQueue = Uart->FifoDepth;
                Properties->MaxRxQueue = Uart->FifoDepth;
                Properties->MaxBaud = SERIAL_BAUD_USER;
                Properties->ProvSubType = SERIAL_SP_RS232;
                Properties->ProvCapabilities = SERIAL_PCF_DTRDSR | SERIAL_PCF_RTSCTS | SERIAL_PCF_TOTALTIMEOUTS |
                                               SERIAL_PCF_INTTIMEOUTS | SERIAL_PCF_PARITY_CHECK;
                Properties->SettableParams = SERIAL_SP_PARITY | SERIAL_SP_BAUD | SERIAL_SP_DATABITS |
                                             SERIAL_SP_STOPBITS | SERIAL_SP_HANDSHAKING;
                Properties->SettableBaud = SERIAL_BAUD_USER | SERIAL_BAUD_9600 | SERIAL_BAUD_19200 |
                                           SERIAL_BAUD_38400 | SERIAL_BAUD_57600 | SERIAL_BAUD_115200;
                Properties->SettableData = SERIAL_DATABITS_5 | SERIAL_DATABITS_6 | SERIAL_DATABITS_7 | SERIAL_DATABITS_8;
                Properties->SettableStopParity = SERIAL_STOPBITS_10 | SERIAL_STOPBITS_15 | SERIAL_STOPBITS_20 |
                                                 SERIAL_PARITY_NONE | SERIAL_PARITY_ODD | SERIAL_PARITY_EVEN |
                                                 SERIAL_PARITY_MARK | SERIAL_PARITY_SPACE;
                Properties->CurrentTxQueue = Uart->FifoDepth;
                Properties->CurrentRxQueue = Uart->FifoDepth;
                Information = sizeof(*Properties);
            }
            break;

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    WdfRequestCompleteWithInformation(Request, Status, Information);
    return Status;
}

static
VOID
AmdUartEvtPurgeFifos(
    _In_ WDFDEVICE Device,
    _In_ BOOLEAN PurgeRxFifo,
    _In_ BOOLEAN PurgeTxFifo)
{
    PAMDUART Uart = AmdUartGetContext(Device);
    UCHAR Fcr = AMDUART_FCR_ENABLE | AMDUART_FCR_RX_TRIG4;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (PurgeRxFifo)
        Fcr |= AMDUART_FCR_CLEAR_RX;
    if (PurgeTxFifo)
        Fcr |= AMDUART_FCR_CLEAR_TX;

    WdfInterruptAcquireLock(Uart->Interrupt);
    AmdUartWrite(Uart, AMDUART_FCR, Fcr);
    if (PurgeRxFifo)
    {
        Uart->RxHead = 0;
        Uart->RxCount = 0;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
NTSTATUS
AmdUartEvtFileOpen(
    _In_ WDFDEVICE Device)
{
    PAMDUART Uart = AmdUartGetContext(Device);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (!Uart->BaudRate)
        Status = AmdUartApplyDefaults(Uart);
    if (!NT_SUCCESS(Status))
        return Status;

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->RxHead = 0;
    Uart->RxCount = 0;
    Uart->RxNotify = FALSE;
    Uart->RxPending = FALSE;
    Uart->TxPending = FALSE;
    Uart->Ier |= AMDUART_IER_RX;
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);

    return STATUS_SUCCESS;
}

static
VOID
AmdUartEvtFileClose(
    _In_ WDFDEVICE Device)
{
    PAMDUART Uart = AmdUartGetContext(Device);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->RxNotify = FALSE;
    Uart->RxPending = FALSE;
    Uart->TxPending = FALSE;
    Uart->Ier &= (UCHAR)~(AMDUART_IER_RX | AMDUART_IER_THRI);
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    Uart->BaudRate = 0;
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
ULONG
AmdUartEvtPioReceiveReadBuffer(
    _In_ SERCX2PIORECEIVE PioReceive,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PAMDUART Uart = AmdUartGetPio(PioReceive)->Uart;
    ULONG Read = 0;

    ASSERT(Uart != NULL);
    ASSERT(Buffer != NULL || Length == 0);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    AmdUartDrainRxLocked(Uart);
    while (Read < Length && Uart->RxCount)
    {
        ASSERT(Uart->RxHead < AMDUART_RX_RING_SIZE);
        Buffer[Read++] = Uart->RxRing[Uart->RxHead];
        Uart->RxHead = (Uart->RxHead + 1) % AMDUART_RX_RING_SIZE;
        Uart->RxCount--;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);

    return Read;
}

static
VOID
AmdUartEvtPioReceiveEnableReady(
    _In_ SERCX2PIORECEIVE PioReceive)
{
    PAMDUART Uart = AmdUartGetPio(PioReceive)->Uart;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    AmdUartDrainRxLocked(Uart);
    if (Uart->RxCount)
    {
        Uart->RxPending = TRUE;
        WdfInterruptQueueDpcForIsr(Uart->Interrupt);
    }
    else
    {
        Uart->RxNotify = TRUE;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
BOOLEAN
AmdUartEvtPioReceiveCancelReady(
    _In_ SERCX2PIORECEIVE PioReceive)
{
    PAMDUART Uart = AmdUartGetPio(PioReceive)->Uart;
    BOOLEAN Cancelled;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Cancelled = Uart->RxNotify;
    Uart->RxNotify = FALSE;
    WdfInterruptReleaseLock(Uart->Interrupt);

    return Cancelled;
}

static
ULONG
AmdUartEvtPioTransmitWriteBuffer(
    _In_ SERCX2PIOTRANSMIT PioTransmit,
    _In_reads_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PAMDUART Uart = AmdUartGetPio(PioTransmit)->Uart;
    UCHAR Lsr;
    ULONG Space;
    ULONG Written = 0;

    ASSERT(Uart != NULL);
    ASSERT(Buffer != NULL || Length == 0);
    ASSERT(Uart->FifoDepth >= AMDUART_DEFAULT_FIFO_DEPTH);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Lsr = AmdUartRead(Uart, AMDUART_LSR);
    if (Lsr != 0xFF)
    {
        if (Lsr & AMDUART_LSR_TEMT)
            Space = Uart->FifoDepth;
        else if (Lsr & AMDUART_LSR_THRE)
            Space = Uart->FifoDepth / 2;
        else
            Space = 0;

        while (Written < Length && Written < Space)
            AmdUartWrite(Uart, AMDUART_THR, Buffer[Written++]);
    }
    WdfInterruptReleaseLock(Uart->Interrupt);

    return Written;
}

static
VOID
AmdUartEvtPioTransmitEnableReady(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PAMDUART Uart = AmdUartGetPio(PioTransmit)->Uart;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->TxPending = FALSE;
    Uart->Ier |= AMDUART_IER_THRI;
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
BOOLEAN
AmdUartEvtPioTransmitCancelReady(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PAMDUART Uart = AmdUartGetPio(PioTransmit)->Uart;
    BOOLEAN Cancelled;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Cancelled = (Uart->Ier & AMDUART_IER_THRI) != 0;
    Uart->Ier &= ~AMDUART_IER_THRI;
    AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);

    return Cancelled;
}

static
VOID
AmdUartEvtDrainTimer(
    _In_ WDFTIMER Timer)
{
    PAMDUART Uart = AmdUartGetContext(WdfTimerGetParentObject(Timer));
    BOOLEAN Complete = FALSE;
    UCHAR Lsr;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    if (!Uart->Draining)
    {
        WdfInterruptReleaseLock(Uart->Interrupt);
        return;
    }

    Lsr = AmdUartRead(Uart, AMDUART_LSR);
    if (Lsr == 0xFF || (Lsr & AMDUART_LSR_TEMT))
    {
        Uart->Draining = FALSE;
        Complete = TRUE;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);

    if (Complete)
        SerCx2PioTransmitDrainFifoComplete(Uart->PioTransmit);
    else
        WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(1));
}

static
VOID
AmdUartEvtPioTransmitDrainFifo(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PAMDUART Uart = AmdUartGetPio(PioTransmit)->Uart;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->Draining = TRUE;
    WdfInterruptReleaseLock(Uart->Interrupt);

    WdfTimerStart(Uart->DrainTimer, 0);
}

static
BOOLEAN
AmdUartEvtPioTransmitCancelDrainFifo(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PAMDUART Uart = AmdUartGetPio(PioTransmit)->Uart;
    BOOLEAN Cancelled;

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Cancelled = Uart->Draining;
    Uart->Draining = FALSE;
    WdfInterruptReleaseLock(Uart->Interrupt);

    WdfTimerStop(Uart->DrainTimer, FALSE);
    return Cancelled;
}

static
VOID
AmdUartEvtPioTransmitPurgeFifo(
    _In_ SERCX2PIOTRANSMIT PioTransmit,
    _In_ ULONG BytesAlreadyTransmittedToFifo)
{
    PAMDUART Uart = AmdUartGetPio(PioTransmit)->Uart;

    UNREFERENCED_PARAMETER(BytesAlreadyTransmittedToFifo);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    AmdUartWrite(Uart, AMDUART_FCR, AMDUART_FCR_ENABLE | AMDUART_FCR_RX_TRIG4 | AMDUART_FCR_CLEAR_TX);
    WdfInterruptReleaseLock(Uart->Interrupt);

    SerCx2PioTransmitPurgeFifoComplete(PioTransmit, 0);
}

static
BOOLEAN
AmdUartEvtInterruptIsr(
    _In_ WDFINTERRUPT Interrupt,
    _In_ ULONG MessageId)
{
    PAMDUART Uart = AmdUartGetContext(WdfInterruptGetDevice(Interrupt));
    BOOLEAN Claimed = FALSE;
    ULONG Loop;
    UCHAR Iir;
    UCHAR Iid;

    UNREFERENCED_PARAMETER(MessageId);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

    for (Loop = 0; Loop < AMDUART_MAX_ISR_LOOPS; Loop++)
    {
        Iir = AmdUartRead(Uart, AMDUART_IIR);
        Iid = Iir & AMDUART_IIR_IID_MASK;
        /* DesignWare busy-detect IID is 0x07 (bit 0 set), so check the full 4-bit IID. */
        if (Iir == 0xFF || Iid == AMDUART_IIR_NO_INT)
            break;

        Claimed = TRUE;
        switch (Iid)
        {
            case AMDUART_IIR_MODEM:
                (VOID)AmdUartRead(Uart, AMDUART_MSR);
                break;

            case AMDUART_IIR_THRE:
                Uart->Ier &= ~AMDUART_IER_THRI;
                Uart->TxPending = TRUE;
                AmdUartWrite(Uart, AMDUART_IER, Uart->Ier);
                break;

            case AMDUART_IIR_BUSY:
                (VOID)AmdUartRead(Uart, AMDUART_USR);
                break;

            case AMDUART_IIR_RDI:
            case AMDUART_IIR_RLSI:
            case AMDUART_IIR_CTI:
            default:
                AmdUartDrainRxLocked(Uart);
                if (Uart->RxCount && Uart->RxNotify)
                {
                    Uart->RxNotify = FALSE;
                    Uart->RxPending = TRUE;
                }
                break;
        }
    }

    if (Uart->RxPending || Uart->TxPending)
        WdfInterruptQueueDpcForIsr(Interrupt);

    return Claimed;
}

static
VOID
AmdUartEvtInterruptDpc(
    _In_ WDFINTERRUPT Interrupt,
    _In_ WDFOBJECT AssociatedObject)
{
    PAMDUART Uart = AmdUartGetContext(WdfInterruptGetDevice(Interrupt));
    BOOLEAN Rx;
    BOOLEAN Tx;

    UNREFERENCED_PARAMETER(AssociatedObject);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    WdfInterruptAcquireLock(Interrupt);
    Rx = Uart->RxPending;
    Tx = Uart->TxPending;
    Uart->RxPending = FALSE;
    Uart->TxPending = FALSE;
    WdfInterruptReleaseLock(Interrupt);

    if (Rx)
        SerCx2PioReceiveReady(Uart->PioReceive);
    if (Tx)
        SerCx2PioTransmitReady(Uart->PioTransmit);
}

static
NTSTATUS
AmdUartEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PAMDUART Uart = AmdUartGetContext(Device);
    ULONG Index;
    ULONG Count;

    UNREFERENCED_PARAMETER(ResourcesRaw);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (Index = 0; Index < Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);

        if (!Resource || Resource->Type != CmResourceTypeMemory || Uart->Base)
            continue;

        if (Resource->u.Memory.Length < AMDUART_MIN_SIZE)
            return STATUS_DEVICE_CONFIGURATION_ERROR;

        Uart->PhysicalBase = (ULONG64)Resource->u.Memory.Start.QuadPart;
        Uart->Base = MmMapIoSpace(Resource->u.Memory.Start, Resource->u.Memory.Length, MmNonCached);
        if (!Uart->Base)
            return STATUS_INSUFFICIENT_RESOURCES;

        Uart->Length = Resource->u.Memory.Length;
    }

    if (!Uart->Base)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Uart->ClockHz = AMDUART_CLOCK_HZ;
    Uart->FifoDepth = AmdUartDetectFifoDepth(Uart);

    ASSERT(Uart->ClockHz == AMDUART_CLOCK_HZ);
    ASSERT(Uart->FifoDepth >= AMDUART_DEFAULT_FIFO_DEPTH);

    return STATUS_SUCCESS;
}

static
NTSTATUS
AmdUartEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PAMDUART Uart = AmdUartGetContext(Device);

    UNREFERENCED_PARAMETER(ResourcesTranslated);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Uart->Base)
        MmUnmapIoSpace(Uart->Base, Uart->Length);

    Uart->Base = NULL;
    Uart->Length = 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
AmdUartEvtD0Entry(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PAMDUART Uart = AmdUartGetContext(Device);

    UNREFERENCED_PARAMETER(PreviousState);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->Mcr = AMDUART_MCR_OUT2;
    AmdUartWrite(Uart, AMDUART_MCR, Uart->Mcr);
    WdfInterruptReleaseLock(Uart->Interrupt);

    AmdUartResetHardware(Uart);
    DPRINT1("AMDUART: %I64x ready, %lu Hz clock, %lu-byte FIFO\n",
            Uart->PhysicalBase, Uart->ClockHz, Uart->FifoDepth);
    return STATUS_SUCCESS;
}

static
NTSTATUS
AmdUartEvtD0Exit(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PAMDUART Uart = AmdUartGetContext(Device);

    UNREFERENCED_PARAMETER(TargetState);

    ASSERT(Uart != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    AmdUartSetIer(Uart, 0, 0xFF);
    return STATUS_SUCCESS;
}

static
NTSTATUS
AmdUartEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS PnpPower;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_INTERRUPT_CONFIG InterruptConfig;
    WDF_TIMER_CONFIG TimerConfig;
    SERCX2_CONFIG Config;
    SERCX2_PIO_RECEIVE_CONFIG ReceiveConfig;
    SERCX2_PIO_TRANSMIT_CONFIG TransmitConfig;
    WDFDEVICE Device;
    PAMDUART Uart;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);

    ASSERT(DeviceInit != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = SerCx2InitializeDeviceInit(DeviceInit);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&PnpPower);
    PnpPower.EvtDevicePrepareHardware = AmdUartEvtPrepareHardware;
    PnpPower.EvtDeviceReleaseHardware = AmdUartEvtReleaseHardware;
    PnpPower.EvtDeviceD0Entry = AmdUartEvtD0Entry;
    PnpPower.EvtDeviceD0Exit = AmdUartEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &PnpPower);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, AMDUART);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    Uart = AmdUartGetContext(Device);
    ASSERT(Uart != NULL);
    Uart->Device = Device;
    Uart->FifoDepth = AMDUART_DEFAULT_FIFO_DEPTH;
    Uart->LineControl.StopBits = STOP_BIT_1;
    Uart->LineControl.Parity = NO_PARITY;
    Uart->LineControl.WordLength = 8;

    SERCX2_CONFIG_INIT(&Config, AmdUartEvtApplyConfig, AmdUartEvtControl, AmdUartEvtPurgeFifos);
    Config.EvtSerCx2FileOpen = AmdUartEvtFileOpen;
    Config.EvtSerCx2FileClose = AmdUartEvtFileClose;
    Status = SerCx2InitializeDevice(Device, &Config);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_INTERRUPT_CONFIG_INIT(&InterruptConfig, AmdUartEvtInterruptIsr, AmdUartEvtInterruptDpc);
    Status = WdfInterruptCreate(Device, &InterruptConfig, WDF_NO_OBJECT_ATTRIBUTES, &Uart->Interrupt);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_TIMER_CONFIG_INIT(&TimerConfig, AmdUartEvtDrainTimer);
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Attributes.ParentObject = Device;
    Status = WdfTimerCreate(&TimerConfig, &Attributes, &Uart->DrainTimer);
    if (!NT_SUCCESS(Status))
        return Status;

    SERCX2_PIO_RECEIVE_CONFIG_INIT(&ReceiveConfig,
                                   AmdUartEvtPioReceiveReadBuffer,
                                   AmdUartEvtPioReceiveEnableReady,
                                   AmdUartEvtPioReceiveCancelReady);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, AMDUART_PIO);
    Status = SerCx2PioReceiveCreate(Device, &ReceiveConfig, &Attributes, &Uart->PioReceive);
    if (!NT_SUCCESS(Status))
        return Status;
    AmdUartGetPio(Uart->PioReceive)->Uart = Uart;

    SERCX2_PIO_TRANSMIT_CONFIG_INIT(&TransmitConfig,
                                    AmdUartEvtPioTransmitWriteBuffer,
                                    AmdUartEvtPioTransmitEnableReady,
                                    AmdUartEvtPioTransmitCancelReady);
    TransmitConfig.EvtSerCx2PioTransmitDrainFifo = AmdUartEvtPioTransmitDrainFifo;
    TransmitConfig.EvtSerCx2PioTransmitCancelDrainFifo = AmdUartEvtPioTransmitCancelDrainFifo;
    TransmitConfig.EvtSerCx2PioTransmitPurgeFifo = AmdUartEvtPioTransmitPurgeFifo;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, AMDUART_PIO);
    Status = SerCx2PioTransmitCreate(Device, &TransmitConfig, &Attributes, &Uart->PioTransmit);
    if (!NT_SUCCESS(Status))
        return Status;
    AmdUartGetPio(Uart->PioTransmit)->Uart = Uart;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    ASSERT(DriverObject != NULL);
    ASSERT(RegistryPath != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    WDF_DRIVER_CONFIG_INIT(&Config, AmdUartEvtDeviceAdd);
    Config.DriverPoolTag = AMDUART_TAG;
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, WDF_NO_HANDLE);
}
