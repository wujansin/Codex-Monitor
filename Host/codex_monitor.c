#include "codex_monitor.h"

#include "config.h"
#include "protocol.h"

#include <stdio.h>
#include <string.h>

static int send_empty(CodexMonitor *monitor, uint8_t command)
{
    return monitor->send == NULL ? -1 :
           monitor->send(monitor->send_context, command, NULL, 0);
}

static int send_state(CodexMonitor *monitor, uint8_t state)
{
    uint8_t data[1] = { state };
    if (monitor->send == NULL) {
        return -1;
    }
    return monitor->send(monitor->send_context, CODEX_CMD_SET_STATE, data, 1);
}

static int send_text(CodexMonitor *monitor, uint8_t line, const char *text)
{
    uint8_t data[CODEX_REPORT_DATA_SIZE];
    size_t length = 0;
    if (monitor->send == NULL || text == NULL) {
        return -1;
    }
    data[0] = line;
    while (text[length] != '\0' && length < CODEX_TEXT_MAX) {
        unsigned char ch = (unsigned char)text[length];
        data[length + 1u] = (uint8_t)((ch >= 0x20u && ch <= 0x7Eu) ? ch : '?');
        ++length;
    }
    if (line == 0) {
        event_adapter_ascii_copy(monitor->detail, sizeof(monitor->detail), text);
    } else {
        event_adapter_ascii_copy(monitor->time_text, sizeof(monitor->time_text), text);
    }
    return monitor->send(monitor->send_context, CODEX_CMD_SET_TEXT, data,
                         (uint8_t)(length + 1u));
}

static void format_elapsed(uint64_t elapsed_ms, char *out, size_t capacity)
{
    unsigned long long seconds = (unsigned long long)(elapsed_ms / 1000u);
    unsigned int hours = (unsigned int)(seconds / 3600u);
    unsigned int minutes = (unsigned int)((seconds / 60u) % 60u);
    unsigned int remainder = (unsigned int)(seconds % 60u);
    if (capacity == 0) {
        return;
    }
    (void)snprintf(out, capacity, "%02u:%02u:%02u", hours, minutes, remainder);
}

void codex_monitor_init(CodexMonitor *monitor, CodexMonitorSendFn send,
                        void *send_context)
{
    if (monitor == NULL) {
        return;
    }
    memset(monitor, 0, sizeof(*monitor));
    monitor->send = send;
    monitor->send_context = send_context;
    monitor->state = CODEX_STATE_DISCONNECTED;
    monitor->reconnect_delay_ms = 1000u;
    strcpy(monitor->time_text, "00:00:00");
}

int codex_monitor_set_state(CodexMonitor *monitor, uint8_t state)
{
    int result;
    if (monitor == NULL || state > CODEX_STATE_ABORTED) {
        return -1;
    }
    result = send_state(monitor, state);
    monitor->state = state;
    return result;
}

int codex_monitor_start(CodexMonitor *monitor, uint64_t now_ms)
{
    int result;
    if (monitor == NULL || monitor->send == NULL) {
        return -1;
    }
    result = send_empty(monitor, CODEX_CMD_GET_VERSION);
    if (result != 0) {
        return result;
    }
    result = codex_monitor_set_state(monitor, CODEX_STATE_READY);
    if (result != 0) {
        return result;
    }
    (void)send_text(monitor, 0, "Ready");
    monitor->started = 1;
    monitor->link_down = 0;
    monitor->reconnect_delay_ms = 1000u;
    monitor->turn_active = 0;
    monitor->last_heartbeat_ms = now_ms;
    monitor->last_time_update_ms = now_ms;
    return 0;
}

static int apply_event(CodexMonitor *monitor, const CodexEvent *event,
                       uint64_t now_ms)
{
    uint8_t next_state;
    const char *summary = event->summary[0] == '\0' ? NULL : event->summary;
    switch (event->kind) {
    case CODEX_EVENT_TURN_STARTED:
        monitor->turn_active = 1;
        monitor->turn_started_ms = now_ms;
        next_state = CODEX_STATE_THINKING;
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        return codex_monitor_set_state(monitor, next_state);
    case CODEX_EVENT_FILE_CHANGED:
        monitor->turn_active = 1;
        next_state = CODEX_STATE_CODING;
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        return codex_monitor_set_state(monitor, next_state);
    case CODEX_EVENT_COMMAND:
        monitor->turn_active = 1;
        next_state = event->is_test_command ? CODEX_STATE_TESTING : CODEX_STATE_CODING;
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        return codex_monitor_set_state(monitor, next_state);
    case CODEX_EVENT_APPROVAL:
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        return codex_monitor_set_state(monitor, CODEX_STATE_WAIT_APPROVAL);
    case CODEX_EVENT_TURN_COMPLETED:
        monitor->turn_active = 0;
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        (void)send_text(monitor, 1, "00:00:00");
        return codex_monitor_set_state(monitor, CODEX_STATE_COMPLETED);
    case CODEX_EVENT_TURN_FAILED:
        monitor->turn_active = 0;
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        return codex_monitor_set_state(monitor, CODEX_STATE_ERROR);
    case CODEX_EVENT_TURN_ABORTED:
        monitor->turn_active = 0;
        if (summary != NULL) (void)send_text(monitor, 0, summary);
        return codex_monitor_set_state(monitor, CODEX_STATE_ABORTED);
    default:
        return 0;
    }
}

int codex_monitor_process_line(CodexMonitor *monitor, const char *json_line,
                               uint64_t now_ms)
{
    CodexEvent event;
    if (monitor == NULL || json_line == NULL) {
        return -1;
    }
    if (!event_adapter_parse_line(json_line, &event)) {
        return 0;
    }
    return apply_event(monitor, &event, now_ms);
}

int codex_monitor_tick(CodexMonitor *monitor, uint64_t now_ms)
{
    int result = 0;
    if (monitor == NULL || !monitor->started) {
        return -1;
    }
    if (monitor->link_down) {
        if (now_ms >= monitor->next_reconnect_ms) {
            if (send_empty(monitor, CODEX_CMD_GET_VERSION) == 0 &&
                send_state(monitor, monitor->state) == 0 &&
                send_text(monitor, 0, monitor->detail) == 0 &&
                send_text(monitor, 1, monitor->time_text) == 0) {
                monitor->link_down = 0;
                monitor->reconnect_delay_ms = 1000u;
                monitor->last_heartbeat_ms = now_ms;
                monitor->last_time_update_ms = now_ms;
            } else {
                monitor->next_reconnect_ms = now_ms + monitor->reconnect_delay_ms;
                if (monitor->reconnect_delay_ms < 5000u) {
                    monitor->reconnect_delay_ms *= 2u;
                    if (monitor->reconnect_delay_ms > 5000u) {
                        monitor->reconnect_delay_ms = 5000u;
                    }
                }
            }
        }
        return monitor->link_down ? -1 : 0;
    }
    if ((uint64_t)(now_ms - monitor->last_heartbeat_ms) >=
        CODEX_HEARTBEAT_INTERVAL_MS) {
        result = send_empty(monitor, CODEX_CMD_HEARTBEAT);
        monitor->last_heartbeat_ms = now_ms;
        if (result != 0) {
            monitor->link_down = 1;
            monitor->next_reconnect_ms = now_ms + monitor->reconnect_delay_ms;
            return result;
        }
    }
    if (monitor->turn_active &&
        (uint64_t)(now_ms - monitor->last_time_update_ms) >= 1000u) {
        char elapsed[16];
        format_elapsed(now_ms - monitor->turn_started_ms, elapsed,
                       sizeof(elapsed));
        if (send_text(monitor, 1, elapsed) != 0 && result == 0) {
            result = -1;
        }
        monitor->last_time_update_ms = now_ms;
    }
    return result;
}

const char *codex_monitor_state_name(const CodexMonitor *monitor)
{
    return monitor == NULL ? "UNKNOWN" : protocol_state_name(monitor->state);
}
