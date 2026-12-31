#ifndef CODEX_MONITOR_EVENT_ADAPTER_H
#define CODEX_MONITOR_EVENT_ADAPTER_H

#include <stdbool.h>
#include <stddef.h>

enum CodexEventKind {
    CODEX_EVENT_UNKNOWN = 0,
    CODEX_EVENT_TURN_STARTED,
    CODEX_EVENT_FILE_CHANGED,
    CODEX_EVENT_COMMAND,
    CODEX_EVENT_APPROVAL,
    CODEX_EVENT_TURN_COMPLETED,
    CODEX_EVENT_TURN_FAILED,
    CODEX_EVENT_TURN_ABORTED
};

#define CODEX_EVENT_TEXT_CAP 160u

typedef struct CodexEvent {
    enum CodexEventKind kind;
    bool success;
    bool is_test_command;
    int exit_code;
    char summary[CODEX_EVENT_TEXT_CAP];
    char path[CODEX_EVENT_TEXT_CAP];
} CodexEvent;

int event_adapter_parse_line(const char *json_line, CodexEvent *out_event);
bool event_adapter_is_test_command(const char *command);
void event_adapter_ascii_copy(char *out, size_t out_capacity,
                              const char *input);
const char *event_adapter_kind_name(enum CodexEventKind kind);

#endif
