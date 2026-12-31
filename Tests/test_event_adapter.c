#include "event_adapter.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    CodexEvent event;

    assert(event_adapter_parse_line("{\"type\":\"turn.started\"}", &event));
    assert(event.kind == CODEX_EVENT_TURN_STARTED);

    assert(event_adapter_parse_line(
        "{\"type\":\"item.completed\",\"item\":{\"type\":\"file_change\",\"changes\":[{\"path\":\"src/main.c\"}]}}",
        &event));
    assert(event.kind == CODEX_EVENT_FILE_CHANGED);
    assert(strcmp(event.path, "src/main.c") == 0);

    assert(event_adapter_parse_line(
        "{\"type\":\"item.started\",\"item\":{\"type\":\"command_execution\",\"command\":\"ctest --output-on-failure\"}}",
        &event));
    assert(event.kind == CODEX_EVENT_COMMAND);
    assert(event.is_test_command);

    assert(event_adapter_parse_line("{\"type\":\"turn.completed\"}", &event));
    assert(event.kind == CODEX_EVENT_TURN_COMPLETED);
    assert(event.success);

    assert(event_adapter_parse_line("{\"type\":\"turn.failed\",\"message\":\"network error\"}",
                                   &event));
    assert(event.kind == CODEX_EVENT_TURN_FAILED);
    assert(!event.success);
    assert(strcmp(event.summary, "network error") == 0);

    assert(event_adapter_parse_line("{\"type\":\"turn.aborted\"}", &event));
    assert(event.kind == CODEX_EVENT_TURN_ABORTED);
    assert(!event.success);

    assert(event_adapter_parse_line(
        "{\"type\":\"approval.requested\",\"reason\":\"run command\"}",
        &event));
    assert(event.kind == CODEX_EVENT_APPROVAL);

    assert(!event_adapter_parse_line("{\"type\":\"thread.started\"}", &event));

    puts("test_event_adapter: PASS");
    return 0;
}
