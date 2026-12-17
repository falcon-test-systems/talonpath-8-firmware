#include "talon.h"

#include <stdio.h>
#include <string.h>

enum { RX_OK = 0, RX_TOO_LONG, RX_INVALID, RX_TIMED_OUT };

static void identify(tp_context *ctx, const char *prefix);
static void report_state(tp_context *ctx, const char *prefix, uint32_t now_ms);

static void reply(tp_context *ctx, const char *text)
{
    ctx->io.write_line(text, ctx->io.user);
}

static void reset_rx(tp_context *ctx)
{
    ctx->rx_length = 0;
    ctx->rx_error = RX_OK;
}

static void inhibit_and_cancel(tp_context *ctx)
{
    ctx->io.inhibit(true, ctx->io.user);
    ctx->drive_channel = 0;
    ctx->pending_channel = 0;
    ctx->lease_active = false;
}

const char *tp_state_name(tp_state state)
{
    switch (state) {
    case TP_STATE_OFF: return "OFF";
    case TP_STATE_RELEASE_WAIT: return "RELEASE_WAIT";
    case TP_STATE_OPERATE_WAIT: return "OPERATE_WAIT";
    case TP_STATE_SELECTED: return "SELECTED";
    case TP_STATE_FAULT: return "FAULT";
    default: return "INVALID";
    }
}

const char *tp_fault_name(tp_fault fault)
{
    switch (fault) {
    case TP_FAULT_NONE: return "NONE";
    case TP_FAULT_HOST_TIMEOUT: return "HOST_TIMEOUT";
    case TP_FAULT_LINK_LOSS: return "LINK_LOSS";
    case TP_FAULT_TRANSPORT: return "TRANSPORT";
    case TP_FAULT_INVALID_ID: return "INVALID_ID";
    default: return "INVALID";
    }
}

void tp_init(tp_context *ctx, const tp_io *io, uint8_t board_index,
             uint8_t reset_flags, uint32_t now_ms)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->io = *io;
    ctx->board_index = board_index;
    ctx->reset_flags = reset_flags;
    ctx->phase_started_ms = now_ms;
    ctx->lease_started_ms = now_ms;
    ctx->rx_last_ms = now_ms;
    ctx->state = TP_STATE_OFF;
    inhibit_and_cancel(ctx);
    ctx->io.address(0, ctx->io.user);
    if (board_index > 3u) {
        ctx->state = TP_STATE_FAULT;
        ctx->fault = TP_FAULT_INVALID_ID;
    }
}

void tp_report_fault(tp_context *ctx, tp_fault fault, uint32_t now_ms)
{
    (void)now_ms;
    inhibit_and_cancel(ctx);
    ctx->fault = (fault == TP_FAULT_NONE) ? TP_FAULT_TRANSPORT : fault;
    ctx->state = TP_STATE_FAULT;
}

void tp_set_link(tp_context *ctx, bool connected, uint32_t now_ms)
{
    if (ctx->link_connected == connected) return;
    ctx->link_connected = connected;
    reset_rx(ctx);
    if (!connected) {
        /* Closing an idle session is ordinary operation. Preserve the first
         * already-latched fault rather than masking it with LINK_LOSS. */
        if (ctx->fault == TP_FAULT_NONE && ctx->state != TP_STATE_OFF)
            ctx->fault = TP_FAULT_LINK_LOSS;
        inhibit_and_cancel(ctx);
        ctx->state = ctx->fault == TP_FAULT_NONE ? TP_STATE_OFF : TP_STATE_FAULT;
    } else {
        /* A new link never clears a fault or restores a selection. Distinct
         * EVENT prefixes cannot be mistaken for solicited OK responses.
         * LINK_READY is last so a host can drain the complete startup banner
         * before sending its first command. */
        identify(ctx, "EVENT");
        report_state(ctx, "EVENT", now_ms);
        reply(ctx, "EVENT LINK_READY");
    }
}

void tp_tick(tp_context *ctx, uint32_t now_ms)
{
    char text[48];
    if (ctx->rx_length != 0u && ctx->rx_error == RX_OK &&
        (uint32_t)(now_ms - ctx->rx_last_ms) >= TP_FRAME_TIMEOUT_MS) {
        ctx->rx_error = RX_TIMED_OUT;
        reply(ctx, "ERR FRAME_TIMEOUT");
        /* Discard to LF: a later suffix must never become a new command. */
    }
    if (ctx->lease_active &&
        (uint32_t)(now_ms - ctx->lease_started_ms) >= TP_LEASE_MS) {
        tp_report_fault(ctx, TP_FAULT_HOST_TIMEOUT, now_ms);
        if (ctx->link_connected) reply(ctx, "ERR HOST_TIMEOUT");
        return;
    }
    if (ctx->state == TP_STATE_RELEASE_WAIT &&
        (uint32_t)(now_ms - ctx->phase_started_ms) >= TP_RELEASE_MS) {
        ctx->io.inhibit(false, ctx->io.user);
        ctx->drive_channel = ctx->pending_channel;
        ctx->state = TP_STATE_OPERATE_WAIT;
        ctx->phase_started_ms = now_ms;
    } else if (ctx->state == TP_STATE_OPERATE_WAIT &&
               (uint32_t)(now_ms - ctx->phase_started_ms) >= TP_OPERATE_MS) {
        ctx->pending_channel = 0;
        ctx->state = TP_STATE_SELECTED;
        (void)snprintf(text, sizeof(text), "OK COMPLETE SELECT %u",
                       (unsigned)ctx->drive_channel);
        reply(ctx, text);
    }
}

static void identify(tp_context *ctx, const char *prefix)
{
    char text[TP_REPLY_CAPACITY];
    (void)snprintf(text, sizeof(text),
        "%s ID MODEL=TalonPath-8 HW=REVA.4 FW=" TP_FW_VERSION
        " PROTO=" TP_PROTOCOL_VERSION
        " INDEX=%u CHANNELS=8 CHAIN=UNSUPPORTED SERIAL=UNPROVISIONED RESET=%02X",
        prefix, (unsigned)ctx->board_index, (unsigned)ctx->reset_flags);
    reply(ctx, text);
}

static void report_state(tp_context *ctx, const char *prefix, uint32_t now_ms)
{
    char text[TP_REPLY_CAPACITY];
    uint32_t lease_ms = 0;
    if (ctx->lease_active) {
        const uint32_t elapsed = now_ms - ctx->lease_started_ms;
        if (elapsed < TP_LEASE_MS) lease_ms = TP_LEASE_MS - elapsed;
    }
    (void)snprintf(text, sizeof(text),
        "%s STATE MODE=%s CMD_CH=%u PENDING=%u CMD_INHIBIT=%u FAULT=%s "
        "LEASE_MS=%lu CONTACTS=UNVERIFIED",
        prefix, tp_state_name(ctx->state), (unsigned)ctx->drive_channel,
        (unsigned)ctx->pending_channel, ctx->drive_channel == 0u ? 1u : 0u,
        tp_fault_name(ctx->fault), (unsigned long)lease_ms);
    reply(ctx, text);
}

static bool parse_channel(const char *s, uint8_t *channel)
{
    unsigned value = 0;
    if (*s == '\0') return false;
    for (; *s != '\0'; ++s) {
        if (*s < '0' || *s > '9') return false;
        /* Bound before multiply, so arbitrarily long numbers cannot wrap. */
        if (value > 8u) return false;
        value = value * 10u + (unsigned)(*s - '0');
    }
    if (value < 1u || value > 8u) return false;
    *channel = (uint8_t)value;
    return true;
}

static void select_channel(tp_context *ctx, uint8_t channel, uint32_t now_ms)
{
    char text[48];
    if (ctx->board_index != 0u) {
        reply(ctx, "ERR CHAIN_UNSUPPORTED");
        return;
    }
    if (ctx->fault != TP_FAULT_NONE) {
        reply(ctx, "ERR FAULT");
        return;
    }
    if (ctx->state == TP_STATE_RELEASE_WAIT ||
        ctx->state == TP_STATE_OPERATE_WAIT) {
        if (channel != ctx->pending_channel) {
            reply(ctx, "ERR BUSY");
            return;
        }
        /* Idempotent repeat: no new break/make or phase timer restart. */
        ctx->lease_started_ms = now_ms;
        (void)snprintf(text, sizeof(text), "OK ACCEPTED SELECT %u",
                       (unsigned)channel);
        reply(ctx, text);
        return;
    }
    if (ctx->state == TP_STATE_SELECTED && channel == ctx->drive_channel) {
        ctx->lease_started_ms = now_ms;
        (void)snprintf(text, sizeof(text), "OK COMPLETE SELECT %u",
                       (unsigned)channel);
        reply(ctx, text);
        return;
    }
    inhibit_and_cancel(ctx);
    ctx->io.address((uint8_t)(channel - 1u), ctx->io.user);
    ctx->pending_channel = channel;
    ctx->state = TP_STATE_RELEASE_WAIT;
    ctx->phase_started_ms = now_ms;
    ctx->lease_active = true;
    ctx->lease_started_ms = now_ms;
    (void)snprintf(text, sizeof(text), "OK ACCEPTED SELECT %u", (unsigned)channel);
    reply(ctx, text);
}

static void execute(tp_context *ctx, uint32_t now_ms)
{
    uint8_t channel;
    const char *cmd = ctx->rx;
    if (strcmp(cmd, "ID?") == 0) identify(ctx, "OK");
    else if (strcmp(cmd, "STATE?") == 0) report_state(ctx, "OK", now_ms);
    else if (strcmp(cmd, "PING") == 0) reply(ctx, "OK PONG");
    else if (strcmp(cmd, "OPEN ALL") == 0) {
        inhibit_and_cancel(ctx);
        ctx->state = ctx->fault == TP_FAULT_NONE ? TP_STATE_OFF : TP_STATE_FAULT;
        reply(ctx, "OK COMPLETE OPEN ALL");
    } else if (strcmp(cmd, "CLEAR FAULT") == 0) {
        inhibit_and_cancel(ctx);
        if (ctx->board_index > 3u) {
            reply(ctx, "ERR INVALID_ID");
        } else {
            ctx->fault = TP_FAULT_NONE;
            ctx->state = TP_STATE_OFF;
            reply(ctx, "OK COMPLETE CLEAR FAULT");
        }
    } else if (strcmp(cmd, "KEEPALIVE") == 0) {
        if (!ctx->lease_active) reply(ctx, "ERR IDLE");
        else {
            ctx->lease_started_ms = now_ms;
            reply(ctx, "OK KEEPALIVE");
        }
    } else if (strncmp(cmd, "SELECT ", 7u) == 0) {
        if (!parse_channel(cmd + 7, &channel)) reply(ctx, "ERR RANGE");
        else select_channel(ctx, channel, now_ms);
    } else reply(ctx, "ERR SYNTAX");
}

void tp_receive(tp_context *ctx, uint8_t byte, uint32_t now_ms)
{
    tp_tick(ctx, now_ms);
    if (!ctx->link_connected) return;
    if (byte == '\n') {
        if (ctx->rx_error == RX_TOO_LONG) reply(ctx, "ERR FRAME_LONG");
        else if (ctx->rx_error == RX_INVALID) reply(ctx, "ERR FRAME_CHAR");
        else if (ctx->rx_error == RX_OK) {
            if (ctx->rx_length != 0u && ctx->rx[ctx->rx_length - 1u] == '\r')
                --ctx->rx_length;
            ctx->rx[ctx->rx_length] = '\0';
            if (ctx->rx_length != 0u) execute(ctx, now_ms);
        }
        reset_rx(ctx);
        return;
    }
    if (ctx->rx_error != RX_OK) return;
    if ((byte < 0x20u && byte != '\r') || byte > 0x7eu ||
        (ctx->rx_length != 0u && ctx->rx[ctx->rx_length - 1u] == '\r')) {
        ctx->rx_error = RX_INVALID;
        return;
    }
    if (ctx->rx_length >= TP_RX_CAPACITY - 1u) {
        ctx->rx_error = RX_TOO_LONG;
        return;
    }
    ctx->rx[ctx->rx_length++] = (char)byte;
    ctx->rx_last_ms = now_ms;
}
