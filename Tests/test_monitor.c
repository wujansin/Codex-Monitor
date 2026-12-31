#include "codex_monitor.h"
#include "protocol.h"

#include <assert.h>
#include <stdio.h>

typedef struct FakeLink {
    int calls;
    uint8_t last_command;
    uint8_t last_state;
} FakeLink;

static int fake_send(void *context, uint8_t command, const uint8_t *data,
                     uint8_t data_length)
{
    FakeLink *link = (FakeLink *)context;
    ++link->calls;
    link->last_command = command;
    if (command == CODEX_CMD_SET_STATE && data_length == 1u) {
        link->last_state = data[0];
    }
    return 0;
}

int main(void)
{
    CodexMonitor monitor;
    FakeLink link = { 0 };
    codex_monitor_init(&monitor, fake_send, &link);
    assert(codex_monitor_start(&monitor, 0) == 0);
    assert(monitor.state == CODEX_STATE_READY);

    assert(codex_monitor_process_line(&monitor, "{\"type\":\"turn.started\"}", 100) == 0);
    assert(monitor.state == CODEX_STATE_THINKING);
    assert(codex_monitor_process_line(&monitor,
        "{\"type\":\"item.started\",\"item\":{\"type\":\"file_change\",\"changes\":[{\"path\":\"main.c\"}]}}",
        200) == 0);
    assert(monitor.state == CODEX_STATE_CODING);
    assert(codex_monitor_process_line(&monitor,
        "{\"type\":\"item.started\",\"item\":{\"type\":\"command_execution\",\"command\":\"pytest -q\"}}",
        300) == 0);
    assert(monitor.state == CODEX_STATE_TESTING);
    assert(codex_monitor_process_line(&monitor,
        "{\"type\":\"turn.completed\"}", 400) == 0);
    assert(monitor.state == CODEX_STATE_COMPLETED);
    assert(codex_monitor_process_line(&monitor, "{\"type\":\"turn.started\"}", 500) == 0);
    assert(codex_monitor_process_line(&monitor, "{\"type\":\"turn.aborted\"}", 600) == 0);
    assert(monitor.state == CODEX_STATE_ABORTED && !monitor.turn_active);
    assert(link.last_state == CODEX_STATE_ABORTED);
    assert(codex_monitor_process_line(&monitor, "{\"type\":\"turn.failed\"}", 700) == 0);
    assert(monitor.state == CODEX_STATE_ERROR);
    assert(codex_monitor_tick(&monitor, 1500) == 0);
    assert(link.calls > 4);

    puts("test_monitor: PASS");
    return 0;
}
