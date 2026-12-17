#ifndef TALON_CORE_H
#define TALON_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Engineering diagnostic values, not qualified switching specifications. */
#define TP_FW_VERSION "0.1.1-diag"
#define TP_PROTOCOL_VERSION "0.1"
#define TP_RELEASE_MS UINT32_C(50)
#define TP_OPERATE_MS UINT32_C(50)
#define TP_LEASE_MS UINT32_C(5000)
#define TP_FRAME_TIMEOUT_MS UINT32_C(1000)
#define TP_RX_CAPACITY 64u
#define TP_REPLY_CAPACITY 192u

typedef enum {
    TP_STATE_OFF = 0,
    TP_STATE_RELEASE_WAIT,
    TP_STATE_OPERATE_WAIT,
    TP_STATE_SELECTED,
    TP_STATE_FAULT
} tp_state;

typedef enum {
    TP_FAULT_NONE = 0,
    TP_FAULT_HOST_TIMEOUT,
    TP_FAULT_LINK_LOSS,
    TP_FAULT_TRANSPORT,
    TP_FAULT_INVALID_ID
} tp_fault;

typedef struct {
    /* true asserts PB0 high; false permits the selected decoder output. */
    void (*inhibit)(bool asserted, void *user);
    /* Called ONLY while inhibit is asserted. Argument is 0..7. */
    void (*address)(uint8_t zero_based_channel, void *user);
    /* A complete response WITHOUT CR/LF. The adapter adds CRLF.
     * Must be nonblocking, must copy text before returning, and must not
     * re-enter the core. On TX overflow, latch transport fault for main loop. */
    void (*write_line)(const char *text, void *user);
    void *user;
} tp_io;

typedef struct {
    tp_io io;
    tp_state state;
    tp_fault fault;
    uint8_t board_index;
    uint8_t reset_flags;
    uint8_t drive_channel;
    uint8_t pending_channel;
    bool link_connected;
    bool lease_active;
    uint32_t phase_started_ms;
    uint32_t lease_started_ms;
    uint32_t rx_last_ms;
    char rx[TP_RX_CAPACITY];
    uint8_t rx_length;
    uint8_t rx_error;
} tp_context;

/* All calls occur in the main context, never from an ISR. now_ms is a
 * monotonic uint32_t millisecond tick and may wrap naturally. */
void tp_init(tp_context *ctx, const tp_io *io, uint8_t board_index,
             uint8_t reset_flags, uint32_t now_ms);
void tp_tick(tp_context *ctx, uint32_t now_ms);
void tp_receive(tp_context *ctx, uint8_t byte, uint32_t now_ms);
/* Call connected=true only when the host session can receive output. A new
 * session emits EVENT ID, EVENT STATE, then EVENT LINK_READY. A disconnect
 * inhibits outputs; an already-OFF core stays fault-free, and any existing
 * fault is preserved. Losing an active/pending selection latches LINK_LOSS. */
void tp_set_link(tp_context *ctx, bool connected, uint32_t now_ms);
void tp_report_fault(tp_context *ctx, tp_fault fault, uint32_t now_ms);
const char *tp_state_name(tp_state state);
const char *tp_fault_name(tp_fault fault);

#endif
