#ifndef CODEX_MONITOR_STATE_MONITOR_H
#define CODEX_MONITOR_STATE_MONITOR_H

#include "event_adapter.h"

#include <stdint.h>

typedef int (*CodexMonitorSendFn)(void *context, uint8_t command,
                                  const uint8_t *data, uint8_t data_length);

typedef struct CodexMonitor {
    CodexMonitorSendFn send;
    void *send_context;
    uint8_t state;
    uint8_t sequence_hint;
    uint64_t turn_started_ms;
    uint64_t last_heartbeat_ms;
    uint64_t last_time_update_ms;
    uint64_t next_reconnect_ms;
    uint32_t reconnect_delay_ms;
    char detail[CODEX_EVENT_TEXT_CAP];
    char time_text[24];
    int turn_active;
    int started;
    int link_down;
} CodexMonitor;

void codex_monitor_init(CodexMonitor *monitor, CodexMonitorSendFn send,
                        void *send_context);
int codex_monitor_start(CodexMonitor *monitor, uint64_t now_ms);
int codex_monitor_process_line(CodexMonitor *monitor, const char *json_line,
                               uint64_t now_ms);
int codex_monitor_tick(CodexMonitor *monitor, uint64_t now_ms);
int codex_monitor_set_state(CodexMonitor *monitor, uint8_t state);
const char *codex_monitor_state_name(const CodexMonitor *monitor);

#endif
