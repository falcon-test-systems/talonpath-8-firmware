#include "talon.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
    exit(1); } } while (0)

typedef struct {
    bool inhibited;
    uint8_t address;
    unsigned make_count;
    unsigned inhibit_count;
    unsigned address_count;
    unsigned reply_count;
    char reply[64][TP_REPLY_CAPACITY];
} fake_hw;

static size_t max_startup_bytes;

static void fake_inhibit(bool asserted, void *user)
{
    fake_hw *hw = user;
    hw->inhibited = asserted;
    if (asserted) ++hw->inhibit_count;
    else ++hw->make_count;
}

static void fake_address(uint8_t address, void *user)
{
    fake_hw *hw = user;
    CHECK(hw->inhibited); /* address may never change during drive */
    CHECK(address < 8u);
    hw->address = address;
    ++hw->address_count;
}

static void fake_reply(const char *text, void *user)
{
    fake_hw *hw = user;
    CHECK(hw->reply_count < 64u);
    CHECK(strlen(text) < TP_REPLY_CAPACITY);
    strcpy(hw->reply[hw->reply_count++], text);
}

static void check_session_banner(const fake_hw *hw, unsigned first)
{
    size_t bytes = 0;
    unsigned i;
    CHECK(hw->reply_count == first + 3u);
    CHECK(strncmp(hw->reply[first], "EVENT ID ", 9u) == 0);
    CHECK(strncmp(hw->reply[first + 1u], "EVENT STATE ", 12u) == 0);
    CHECK(strcmp(hw->reply[first + 2u], "EVENT LINK_READY") == 0);
    for (i = first; i < first + 3u; ++i)
        bytes += strlen(hw->reply[i]) + 2u; /* adapter appends CRLF */
    CHECK(bytes <= 512u);
    /* Even two maximum-length formatted lines plus LINK_READY and all CRLFs
     * fit the adapter's empty 512-byte queue at a new session boundary. */
    CHECK(2u * (TP_REPLY_CAPACITY + 1u) + sizeof("EVENT LINK_READY") + 1u <= 512u);
    if (bytes > max_startup_bytes) max_startup_bytes = bytes;
}

static void setup(tp_context *ctx, fake_hw *hw, uint8_t index, uint32_t now)
{
    const tp_io io = {fake_inhibit, fake_address, fake_reply, hw};
    memset(hw, 0, sizeof(*hw));
    tp_init(ctx, &io, index, 0x05u, now);
    tp_set_link(ctx, true, now);
    check_session_banner(hw, 0);
}

static void send(tp_context *ctx, const char *s, uint32_t now)
{
    while (*s) tp_receive(ctx, (uint8_t)*s++, now);
}

static const char *last(fake_hw *hw)
{
    CHECK(hw->reply_count > 0);
    return hw->reply[hw->reply_count - 1u];
}

static void test_startup_and_identity(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    CHECK(ctx.state == TP_STATE_OFF && hw.inhibited && hw.make_count == 0);
    CHECK(ctx.drive_channel == 0 && ctx.pending_channel == 0);
    send(&ctx, "ID?\r\n", 1);
    CHECK(strstr(last(&hw), "HW=REVA.4") != NULL);
    CHECK(strstr(last(&hw), "SERIAL=UNPROVISIONED") != NULL);
    CHECK(strstr(last(&hw), "RESET=05") != NULL);
    send(&ctx, "STATE?\n", 2);
    CHECK(strstr(last(&hw), "CONTACTS=UNVERIFIED") != NULL);
    CHECK(strstr(last(&hw), "CMD_CH=0") != NULL);
}

static void test_session_banner(void)
{
    tp_context ctx;
    fake_hw hw;
    const tp_io io = {fake_inhibit, fake_address, fake_reply, &hw};
    memset(&hw, 0, sizeof(hw));
    tp_init(&ctx, &io, 0, 0x05u, 0);
    CHECK(hw.reply_count == 0); /* power-up alone has no receiving host */
    tp_set_link(&ctx, false, 0);
    CHECK(hw.reply_count == 0);
    tp_set_link(&ctx, true, 1);
    check_session_banner(&hw, 0);
    CHECK(strstr(hw.reply[0], "FW=" TP_FW_VERSION) != NULL);
    CHECK(strstr(hw.reply[0], "RESET=05") != NULL);
    CHECK(strstr(hw.reply[1], "MODE=OFF CMD_CH=0 PENDING=0 CMD_INHIBIT=1") != NULL);
    CHECK(strstr(hw.reply[1], "FAULT=NONE LEASE_MS=0 CONTACTS=UNVERIFIED") != NULL);
    CHECK(hw.make_count == 0 && hw.inhibited);

    send(&ctx, "ID?\n", 2);
    send(&ctx, "STATE?\n", 3);
    CHECK(strncmp(hw.reply[3], "OK ID ", 6u) == 0);
    CHECK(strncmp(hw.reply[4], "OK STATE ", 9u) == 0);
    /* Unsolicited and solicited messages share the same payload formatter. */
    CHECK(strcmp(hw.reply[0] + 6u, hw.reply[3] + 3u) == 0);
    CHECK(strcmp(hw.reply[1] + 6u, hw.reply[4] + 3u) == 0);
    tp_set_link(&ctx, true, 4);
    CHECK(hw.reply_count == 5); /* no duplicate banner for an unchanged link */

    tp_set_link(&ctx, false, 5);
    CHECK(hw.reply_count == 5 && ctx.fault == TP_FAULT_NONE);
    tp_set_link(&ctx, true, 6);
    check_session_banner(&hw, 5);
    CHECK(strcmp(hw.reply[0], hw.reply[5]) == 0);
    CHECK(strcmp(hw.reply[1], hw.reply[6]) == 0);
    CHECK(hw.make_count == 0 && hw.inhibited);
}

static void test_all_eight_channels_and_deadlines(void)
{
    unsigned ch;
    for (ch = 1; ch <= 8; ++ch) {
        tp_context ctx;
        fake_hw hw;
        char command[20];
        setup(&ctx, &hw, 0, 1000);
        snprintf(command, sizeof(command), "SELECT %u\n", ch);
        send(&ctx, command, 1000);
        CHECK(ctx.state == TP_STATE_RELEASE_WAIT && hw.inhibited);
        CHECK(hw.address == ch - 1u);
        CHECK(strncmp(last(&hw), "OK ACCEPTED", 11) == 0);
        tp_tick(&ctx, 1049);
        CHECK(hw.make_count == 0);
        tp_tick(&ctx, 1050);
        CHECK(ctx.state == TP_STATE_OPERATE_WAIT && !hw.inhibited);
        CHECK(ctx.drive_channel == ch);
        tp_tick(&ctx, 1099);
        CHECK(ctx.state == TP_STATE_OPERATE_WAIT);
        tp_tick(&ctx, 1100);
        CHECK(ctx.state == TP_STATE_SELECTED && ctx.pending_channel == 0);
        CHECK(strncmp(last(&hw), "OK COMPLETE SELECT", 18) == 0);
        send(&ctx, "OPEN ALL\n", 1101);
        CHECK(hw.inhibited && ctx.drive_channel == 0);
    }
}

static void test_invalid_commands_preserve_selection(void)
{
    const char *bad[] = {"SELECT 0\n", "SELECT 9\n", "SELECT -1\n",
        "SELECT 256\n", "SELECT 4294967297\n", "SELECT 2junk\n",
        "SELECT \n", "SELECT 2 \n", "SELECT\n", "select 2\n",
        " SELECT 2\n", "SELECT +2\n", "SELECT 1;OPEN ALL\n"};
    tp_context ctx;
    fake_hw hw;
    unsigned i;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 3\n", 0);
    tp_tick(&ctx, 50);
    tp_tick(&ctx, 100);
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        send(&ctx, bad[i], 101u + i);
        CHECK(strncmp(last(&hw), "ERR ", 4) == 0);
        CHECK(ctx.state == TP_STATE_SELECTED && ctx.drive_channel == 3u);
        CHECK(hw.make_count == 1 && hw.address == 2 && !hw.inhibited);
        CHECK(ctx.lease_started_ms == 0u);
    }
}

static void test_busy_and_same_channel_idempotence(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 2\n", 0);
    send(&ctx, "SELECT 4\n", 20);
    CHECK(strcmp(last(&hw), "ERR BUSY") == 0);
    CHECK(ctx.pending_channel == 2 && ctx.phase_started_ms == 0);
    send(&ctx, "SELECT 2\n", 40);
    CHECK(ctx.phase_started_ms == 0 && ctx.lease_started_ms == 40);
    tp_tick(&ctx, 50);
    send(&ctx, "SELECT 2\n", 70);
    CHECK(ctx.phase_started_ms == 50 && hw.make_count == 1);
    tp_tick(&ctx, 100);
    send(&ctx, "SELECT 2\n", 140);
    CHECK(hw.make_count == 1 && ctx.lease_started_ms == 140);
    CHECK(strcmp(last(&hw), "OK COMPLETE SELECT 2") == 0);
}

static void test_switch_break_and_open_cancels(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 1\n", 0);
    tp_tick(&ctx, 50);
    tp_tick(&ctx, 100);
    send(&ctx, "SELECT 8\n", 101);
    CHECK(hw.inhibited && hw.address == 7 && ctx.drive_channel == 0);
    send(&ctx, "OPEN ALL\n", 120);
    tp_tick(&ctx, 1000);
    CHECK(hw.inhibited && hw.make_count == 1 && ctx.state == TP_STATE_OFF);
    CHECK(ctx.pending_channel == 0 && !ctx.lease_active);
    send(&ctx, "SELECT 8\n", 1000);
    tp_tick(&ctx, 1050);
    send(&ctx, "OPEN ALL\n", 1070);
    tp_tick(&ctx, 1100);
    CHECK(ctx.state == TP_STATE_OFF && hw.inhibited);
    CHECK(strcmp(last(&hw), "OK COMPLETE OPEN ALL") == 0);
}

static void test_query_does_not_renew_lease(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 1\n", 0);
    tp_tick(&ctx, 50);
    tp_tick(&ctx, 100);
    send(&ctx, "STATE?\n", 4999);
    CHECK(ctx.lease_started_ms == 0);
    tp_tick(&ctx, 5000);
    CHECK(ctx.fault == TP_FAULT_HOST_TIMEOUT && hw.inhibited);
    CHECK(strcmp(last(&hw), "ERR HOST_TIMEOUT") == 0);
    send(&ctx, "SELECT 2\n", 5001);
    CHECK(strcmp(last(&hw), "ERR FAULT") == 0);
    send(&ctx, "CLEAR FAULT\n", 5002);
    CHECK(ctx.state == TP_STATE_OFF && hw.inhibited && ctx.fault == TP_FAULT_NONE);
    tp_tick(&ctx, 9000);
    CHECK(hw.make_count == 1); /* clear did not restart old selection */
}

static void test_keepalive_and_expiry_boundary(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "KEEPALIVE\n", 0);
    CHECK(strcmp(last(&hw), "ERR IDLE") == 0);
    send(&ctx, "SELECT 7\n", 1);
    tp_tick(&ctx, 51);
    tp_tick(&ctx, 101);
    send(&ctx, "KEEPALIVE\n", 4000);
    tp_tick(&ctx, 8999);
    CHECK(ctx.state == TP_STATE_SELECTED && !hw.inhibited);
    send(&ctx, "KEEPALIVE\n", 9000);
    CHECK(ctx.fault == TP_FAULT_HOST_TIMEOUT && hw.inhibited);
    CHECK(strcmp(last(&hw), "ERR IDLE") == 0);
}

static void test_overlong_and_control_char_frames(void)
{
    tp_context ctx;
    fake_hw hw;
    unsigned i;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 1", 0);
    for (i = 0; i < 1000; ++i) tp_receive(&ctx, ' ', 0);
    send(&ctx, "\n", 1);
    CHECK(strcmp(last(&hw), "ERR FRAME_LONG") == 0 && hw.make_count == 0);
    send(&ctx, "SELECT 1", 2);
    tp_receive(&ctx, 0, 2);
    send(&ctx, "\n", 2);
    CHECK(strcmp(last(&hw), "ERR FRAME_CHAR") == 0 && hw.make_count == 0);
    send(&ctx, "SELECT 1\rX\n", 3);
    CHECK(strcmp(last(&hw), "ERR FRAME_CHAR") == 0 && hw.make_count == 0);
    send(&ctx, "SELECT 1\r\n", 4);
    CHECK(ctx.state == TP_STATE_RELEASE_WAIT);
}

static void test_partial_frame_timeout_cannot_execute_suffix(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SEL", 0);
    tp_tick(&ctx, 1000);
    CHECK(strcmp(last(&hw), "ERR FRAME_TIMEOUT") == 0);
    send(&ctx, "ECT 8\n", 1100);
    CHECK(hw.make_count == 0 && ctx.state == TP_STATE_OFF);
    send(&ctx, "SELECT 2\n", 1101);
    CHECK(ctx.state == TP_STATE_RELEASE_WAIT && ctx.pending_channel == 2);
}

static void test_idle_disconnect_reconnect_is_clean(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SEL", 1);
    tp_set_link(&ctx, false, 2);
    CHECK(!ctx.link_connected && ctx.state == TP_STATE_OFF);
    CHECK(ctx.fault == TP_FAULT_NONE && hw.inhibited && hw.make_count == 0);
    CHECK(ctx.drive_channel == 0 && ctx.pending_channel == 0 && !ctx.lease_active);
    tp_set_link(&ctx, false, 3);
    CHECK(ctx.fault == TP_FAULT_NONE);
    tp_set_link(&ctx, true, 4);
    send(&ctx, "ECT 1\n", 5); /* an old partial command cannot cross sessions */
    CHECK(strcmp(last(&hw), "ERR SYNTAX") == 0 && hw.make_count == 0);
    send(&ctx, "SELECT 1\n", 6); /* no fault clear is required */
    CHECK(ctx.state == TP_STATE_RELEASE_WAIT);
    tp_tick(&ctx, 56);
    tp_tick(&ctx, 106);
    send(&ctx, "OPEN ALL\n", 107);
    tp_set_link(&ctx, false, 108);
    CHECK(ctx.state == TP_STATE_OFF && ctx.fault == TP_FAULT_NONE && hw.inhibited);
    tp_set_link(&ctx, true, 109);
    send(&ctx, "SELECT 2\n", 110);
    CHECK(ctx.state == TP_STATE_RELEASE_WAIT && ctx.fault == TP_FAULT_NONE);
    CHECK(hw.make_count == 1); /* reconnect did not restore the old selection */
}

static void test_disconnect_cancels_and_fault_latches(void)
{
    unsigned phase;
    for (phase = 0; phase < 3u; ++phase) {
        tp_context ctx;
        fake_hw hw;
        const unsigned expected_makes = phase == 0u ? 0u : 1u;
        setup(&ctx, &hw, 0, 0);
        send(&ctx, "SELECT 4\n", 0);
        if (phase >= 1u) tp_tick(&ctx, 50);
        if (phase >= 2u) tp_tick(&ctx, 100);
        tp_set_link(&ctx, false, phase == 0u ? 49u : phase == 1u ? 75u : 101u);
        CHECK(hw.inhibited && ctx.state == TP_STATE_FAULT);
        CHECK(ctx.fault == TP_FAULT_LINK_LOSS);
        CHECK(ctx.drive_channel == 0 && ctx.pending_channel == 0 && !ctx.lease_active);
        tp_tick(&ctx, 1000);
        CHECK(hw.make_count == expected_makes);
        send(&ctx, "CLEAR FAULT\nSELECT 2\n", 1001);
        CHECK(hw.make_count == expected_makes && ctx.state == TP_STATE_FAULT);
        tp_set_link(&ctx, true, 1002);
        CHECK(ctx.fault == TP_FAULT_LINK_LOSS && hw.inhibited);
        send(&ctx, "SELECT 2\n", 1002);
        CHECK(strcmp(last(&hw), "ERR FAULT") == 0);
        send(&ctx, "CLEAR FAULT\nSELECT 2\n", 1003);
        CHECK(ctx.state == TP_STATE_RELEASE_WAIT);
    }
}

static void test_disconnect_preserves_existing_fault(void)
{
    const tp_fault faults[] = {TP_FAULT_HOST_TIMEOUT, TP_FAULT_LINK_LOSS,
                              TP_FAULT_TRANSPORT, TP_FAULT_INVALID_ID};
    unsigned i;
    for (i = 0; i < sizeof(faults) / sizeof(faults[0]); ++i) {
        tp_context ctx;
        fake_hw hw;
        char fault_text[40];
        unsigned first;
        setup(&ctx, &hw, faults[i] == TP_FAULT_INVALID_ID ? 255u : 0u, 0);
        if (ctx.fault != faults[i]) tp_report_fault(&ctx, faults[i], 1);
        tp_set_link(&ctx, false, 2);
        CHECK(ctx.fault == faults[i] && ctx.state == TP_STATE_FAULT);
        CHECK(hw.inhibited && ctx.drive_channel == 0 && ctx.pending_channel == 0);
        first = hw.reply_count;
        tp_set_link(&ctx, true, 3);
        check_session_banner(&hw, first);
        snprintf(fault_text, sizeof(fault_text), "FAULT=%s", tp_fault_name(faults[i]));
        CHECK(strstr(hw.reply[first + 1u], fault_text) != NULL);
        CHECK(ctx.fault == faults[i] && ctx.state == TP_STATE_FAULT);
        send(&ctx, "OPEN ALL\n", 4);
        tp_set_link(&ctx, false, 5);
        CHECK(ctx.fault == faults[i] && hw.make_count == 0);
    }
}

static void test_nonzero_and_invalid_id(void)
{
    uint8_t index;
    for (index = 1; index <= 3; ++index) {
        tp_context ctx;
        fake_hw hw;
        setup(&ctx, &hw, index, 0);
        send(&ctx, "SELECT 1\n", 0);
        CHECK(strcmp(last(&hw), "ERR CHAIN_UNSUPPORTED") == 0);
        tp_tick(&ctx, 1000);
        CHECK(hw.inhibited && hw.make_count == 0);
    }
    {
        tp_context ctx;
        fake_hw hw;
        setup(&ctx, &hw, 255, 0);
        send(&ctx, "CLEAR FAULT\n", 1);
        CHECK(ctx.fault == TP_FAULT_INVALID_ID);
        CHECK(strcmp(last(&hw), "ERR INVALID_ID") == 0);
    }
}

static void test_uptime_wrap(void)
{
    tp_context ctx;
    fake_hw hw;
    const uint32_t start = UINT32_MAX - 24u;
    setup(&ctx, &hw, 0, start);
    send(&ctx, "SELECT 8\n", start);
    tp_tick(&ctx, start + 49u);
    CHECK(hw.inhibited);
    tp_tick(&ctx, start + 50u);
    CHECK(!hw.inhibited);
    tp_tick(&ctx, start + 100u);
    CHECK(ctx.state == TP_STATE_SELECTED);
    tp_tick(&ctx, start + 5000u);
    CHECK(ctx.fault == TP_FAULT_HOST_TIMEOUT && hw.inhibited);
}

static void test_late_scheduler_cannot_skip_operate_guard(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 3\n", 0);
    tp_tick(&ctx, 1000);
    CHECK(ctx.state == TP_STATE_OPERATE_WAIT);
    tp_tick(&ctx, 1049);
    CHECK(ctx.state == TP_STATE_OPERATE_WAIT);
    tp_tick(&ctx, 1050);
    CHECK(ctx.state == TP_STATE_SELECTED);
}

static void test_fault_cancels_pending(void)
{
    tp_context ctx;
    fake_hw hw;
    setup(&ctx, &hw, 0, 0);
    send(&ctx, "SELECT 4\n", 0);
    tp_tick(&ctx, 50);
    tp_report_fault(&ctx, TP_FAULT_TRANSPORT, 60);
    tp_tick(&ctx, 1000);
    CHECK(ctx.state == TP_STATE_FAULT && hw.inhibited && ctx.pending_channel == 0);
    send(&ctx, "OPEN ALL\n", 1001);
    CHECK(ctx.fault == TP_FAULT_TRANSPORT);
    send(&ctx, "CLEAR FAULT\n", 1002);
    CHECK(ctx.fault == TP_FAULT_NONE && ctx.state == TP_STATE_OFF && hw.inhibited);
}

int main(void)
{
    test_startup_and_identity();
    test_session_banner();
    test_all_eight_channels_and_deadlines();
    test_invalid_commands_preserve_selection();
    test_busy_and_same_channel_idempotence();
    test_switch_break_and_open_cancels();
    test_query_does_not_renew_lease();
    test_keepalive_and_expiry_boundary();
    test_overlong_and_control_char_frames();
    test_partial_frame_timeout_cannot_execute_suffix();
    test_idle_disconnect_reconnect_is_clean();
    test_disconnect_cancels_and_fault_latches();
    test_disconnect_preserves_existing_fault();
    test_nonzero_and_invalid_id();
    test_uptime_wrap();
    test_late_scheduler_cannot_skip_operate_guard();
    test_fault_cancels_pending();
    puts("PASS: 17 core behavior test groups (native CPU, simulated GPIO/transport).");
    printf("Startup banner: maximum observed %lu bytes including CRLF; bounded below 512 bytes.\n",
           (unsigned long)max_startup_bytes);
    return 0;
}
