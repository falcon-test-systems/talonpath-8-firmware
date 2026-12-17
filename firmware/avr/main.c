/* TalonPath-8 REVA.4 engineering diagnostic adapter, 0.1.1.
 * No Arduino core, bootloader, follower firmware, or contact feedback.
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/power.h>
#include <avr/wdt.h>
#include <util/atomic.h>
#include <util/delay.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "Descriptors.h"
#include "../core/talon.h"

#if !defined(__AVR_ATmega32U4__) || F_CPU != 16000000UL
#error "This adapter is exclusively for ATmega32U4 REVA.4 at 16MHz."
#endif

#define ADDRESS_MASK (_BV(PB4) | _BV(PB5) | _BV(PB6))
#define TX_CAPACITY 512u
#define RX_BYTES_PER_PASS 16u

static uint8_t reset_flags __attribute__((section(".noinit")));
static volatile uint32_t ticks_ms;
static volatile bool usb_online;
static volatile bool loss_pending = true;
static volatile bool output_gate;
static volatile bool endpoints_ready;
static bool session_active;
static bool transport_error;
static bool transport_notice;
static char tx_queue[TX_CAPACITY];
static uint16_t tx_head;
static uint16_t tx_tail;
static uint16_t tx_count;
static bool tx_need_zlp;
static tp_context core;

static USB_ClassInfo_CDC_Device_t cdc = {
    .Config = {
        .ControlInterfaceNumber = INTERFACE_ID_CDC_CCI,
        .DataINEndpoint = {.Address = CDC_TX_EPADDR, .Size = CDC_TXRX_EPSIZE, .Banks = 1},
        .DataOUTEndpoint = {.Address = CDC_RX_EPADDR, .Size = CDC_TXRX_EPSIZE, .Banks = 1},
        .NotificationEndpoint = {.Address = CDC_NOTIFICATION_EPADDR, .Size = CDC_NOTIFICATION_EPSIZE, .Banks = 1}
    }
};

/* .init3 executes before initialized globals and main. Latch HIGH before DDR.
 * No return: AVR startup sections deliberately fall through to the next one. */
void early_inhibit(void) __attribute__((naked, used, section(".init3")));
void early_inhibit(void)
{
    PORTB |= _BV(PB0);
    DDRB |= _BV(PB0);
    reset_flags = MCUSR;
    MCUSR = 0;
    wdt_disable();
}

ISR(TIMER1_COMPA_vect) { ++ticks_ms; }

static uint32_t now_ms(void)
{
    uint32_t result;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { result = ticks_ms; }
    return result;
}

/* May run from a USB ISR. Never call the portable core from this path. */
static void invalidate_link(void)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        PORTB |= _BV(PB0);
        output_gate = false;
        usb_online = false;
        loss_pending = true;
    }
}

static void drive_inhibit(bool asserted, void *user)
{
    (void)user;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        /* Recheck the live gate here, not only in the caller's cached state.
         * A disconnect ISR may have occurred between core state transitions. */
        if (asserted || !output_gate || !usb_online || loss_pending ||
            !session_active || transport_error || transport_notice ||
            USB_DeviceState != DEVICE_STATE_Configured) {
            PORTB |= _BV(PB0);
        } else {
            PORTB &= (uint8_t)~_BV(PB0);
        }
    }
}

static void drive_address(uint8_t address, void *user)
{
    (void)user;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        const uint8_t preserved = PORTB & (uint8_t)~ADDRESS_MASK;
        /* Preserve PB1..3 (ISP), PB7 (reserved), and assert PB0 before change. */
        PORTB |= _BV(PB0);
        PORTB = preserved | _BV(PB0) | ((address & 7u) << PB4);
    }
}

static void queue_byte(char value)
{
    tx_queue[tx_head] = value;
    tx_head = (tx_head + 1u) % TX_CAPACITY;
    ++tx_count;
}

static void write_line(const char *line, void *user)
{
    const size_t length = strlen(line);
    (void)user;
    if (!session_active) return;
    if (length + 2u > TX_CAPACITY - tx_count) {
        /* Preserve prior complete queued lines; never overwrite or block.
         * Fault is delivered to the nonreentrant core on the next main pass. */
        drive_inhibit(true, NULL);
        transport_error = true;
        transport_notice = true;
        return;
    }
    while (*line != '\0') queue_byte(*line++);
    queue_byte('\r');
    queue_byte('\n');
}

static void reset_tx(void)
{
    tx_head = tx_tail = tx_count = 0;
    tx_need_zlp = false;
    transport_error = transport_notice = false;
}

/* Discard banked data that predates the current DTR session. A host must wait
 * for EVENT LINK_READY before sending its first complete command. */
static void discard_rx_bank(void)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (endpoints_ready && USB_DeviceState == DEVICE_STATE_Configured) {
            Endpoint_SelectEndpoint(CDC_RX_EPADDR);
            if (Endpoint_IsOUTReceived()) Endpoint_ClearOUT();
        }
    }
}

static void service_link(uint32_t now)
{
    bool lost;
    bool desired;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        lost = loss_pending;
        loss_pending = false;
        desired = usb_online && endpoints_ready && USB_DeviceState == DEVICE_STATE_Configured;
    }
    if (lost || (!desired && session_active)) {
        session_active = false;
        output_gate = false;
        tp_set_link(&core, false, now);
        reset_tx();
    }
    if (!desired) {
        discard_rx_bank();
        return;
    }
    if (!session_active) {
        discard_rx_bank();
        session_active = true;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            output_gate = usb_online && !loss_pending && endpoints_ready &&
                          USB_DeviceState == DEVICE_STATE_Configured;
        }
        /* The core queues identity/state and LINK_READY last. It can only
         * announce startup once a configured, DTR-asserted host is present;
         * nothing is sent at power-up before the host can receive it. */
        tp_set_link(&core, true, now);
    }
}

static void service_tx(void)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (session_active && usb_online && !loss_pending && endpoints_ready &&
            USB_DeviceState == DEVICE_STATE_Configured) {
            Endpoint_SelectEndpoint(CDC_TX_EPADDR);
            if (Endpoint_IsINReady()) {
                uint8_t count = 0;
                while (tx_count != 0u && count < CDC_TXRX_EPSIZE) {
                    Endpoint_Write_8(tx_queue[tx_tail]);
                    tx_tail = (tx_tail + 1u) % TX_CAPACITY;
                    --tx_count;
                    ++count;
                }
                if (count != 0u) {
                    Endpoint_ClearIN();
                    tx_need_zlp = count == CDC_TXRX_EPSIZE;
                } else if (tx_need_zlp) {
                    Endpoint_ClearIN();
                    tx_need_zlp = false;
                }
            }
        }
    }
}

static int16_t read_byte(void)
{
    int16_t value = -1;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (session_active && usb_online && !loss_pending && endpoints_ready &&
            USB_DeviceState == DEVICE_STATE_Configured) {
            Endpoint_SelectEndpoint(CDC_RX_EPADDR);
            if (Endpoint_IsOUTReceived()) {
                if (Endpoint_BytesInEndpoint()) value = Endpoint_Read_8();
                if (!Endpoint_BytesInEndpoint()) Endpoint_ClearOUT();
            }
        }
    }
    return value;
}

static uint8_t sample_index(void)
{
    const uint8_t first = (uint8_t)(~PINF) & 3u;
    uint8_t sample;
    for (sample = 0; sample < 20; ++sample) {
        _delay_ms(1);
        if (((uint8_t)(~PINF) & 3u) != first) return 0xffu;
    }
    return first;
}

static void hardware_init(void)
{
    clock_prescale_set(clock_div_1);
    PORTB = (PORTB & (uint8_t)~ADDRESS_MASK) | _BV(PB0);
    DDRB |= ADDRESS_MASK | _BV(PB0);
    PORTE &= (uint8_t)~_BV(PE6);
    DDRE |= _BV(PE6);
    DDRF &= (uint8_t)~(_BV(PF0) | _BV(PF1));
    PORTF &= (uint8_t)~(_BV(PF0) | _BV(PF1));
    ADCSRA = 0;
    DIDR0 &= (uint8_t)~(_BV(ADC0D) | _BV(ADC1D));
    TWCR = 0;
    DDRD &= (uint8_t)~(_BV(PD0) | _BV(PD1));
    PORTD &= (uint8_t)~(_BV(PD0) | _BV(PD1));
    /* 16MHz / 64 / (249+1) = 1kHz. Timer1 has no output-compare pin drive. */
    TCCR1A = 0;
    TCCR1B = _BV(WGM12) | _BV(CS11) | _BV(CS10);
    TCNT1 = 0;
    OCR1A = 249;
    TIFR1 = _BV(OCF1A);
    TIMSK1 = _BV(OCIE1A);
}

int main(void)
{
    const tp_io io = {drive_inhibit, drive_address, write_line, NULL};
    uint8_t board_index;
    hardware_init();
    board_index = sample_index();
    tp_init(&core, &io, board_index, reset_flags, 0);
    USB_Init();
    USB_Device_CurrentlySelfPowered = true;
    wdt_enable(WDTO_250MS);
    sei();

    for (;;) {
        uint8_t budget;
        uint32_t now;
        USB_USBTask();
        now = now_ms();
        service_link(now);
        if (transport_error) {
            transport_error = false;
            tp_report_fault(&core, TP_FAULT_TRANSPORT, now);
        }
        tp_tick(&core, now);
        service_tx();
        if (transport_notice && TX_CAPACITY - tx_count >= 17u) {
            transport_notice = false;
            write_line("ERR TRANSPORT", NULL);
        }
        /* Bound the input work so a flooding host cannot starve lease expiry. */
        for (budget = 0; budget < RX_BYTES_PER_PASS && !transport_error &&
                         !transport_notice; ++budget) {
            const int16_t byte = read_byte();
            if (byte < 0) break;
            tp_receive(&core, (uint8_t)byte, now_ms());
        }
        /* Heartbeat only; this LED is not relay/contact feedback. */
        if ((now_ms() / 500u) & 1u) PORTE |= _BV(PE6);
        else PORTE &= (uint8_t)~_BV(PE6);
        wdt_reset();
    }
}

void EVENT_USB_Device_Disconnect(void)
{
    endpoints_ready = false;
    invalidate_link();
}

void EVENT_USB_Device_Reset(void)
{
    endpoints_ready = false;
    invalidate_link();
    USB_Device_CurrentlySelfPowered = true;
}

void EVENT_USB_Device_Suspend(void) { invalidate_link(); }

void EVENT_USB_Device_ConfigurationChanged(void)
{
    invalidate_link();
    endpoints_ready = CDC_Device_ConfigureEndpoints(&cdc);
    USB_Device_CurrentlySelfPowered = true;
}

void EVENT_USB_Device_ControlRequest(void)
{
    CDC_Device_ProcessControlRequest(&cdc);
}

void EVENT_CDC_Device_ControLineStateChanged(USB_ClassInfo_CDC_Device_t *const info)
{
    const bool dtr = (info->State.ControlLineStates.HostToDevice & CDC_CONTROL_LINE_OUT_DTR) != 0;
    if (!dtr) invalidate_link();
    else {
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            usb_online = endpoints_ready && USB_DeviceState == DEVICE_STATE_Configured;
        }
    }
}
