#ifndef CODEX_MONITOR_PROCESS_RUNNER_H
#define CODEX_MONITOR_PROCESS_RUNNER_H

#include <stddef.h>

typedef struct ProcessRunner {
    void *process_handle;
    void *stdout_read;
    void *stderr_read;
    void *stderr_thread;
    char stdout_buffer[8192];
    size_t stdout_length;
    int started;
    int exited;
    int exit_code;
} ProcessRunner;

int process_runner_start(ProcessRunner *runner, const char *executable_utf8,
                         const char *prompt_utf8);
/* Returns 1 with a complete line, 0 when no line is ready, -1 on end/error. */
int process_runner_poll_stdout_line(ProcessRunner *runner, char *line,
                                    size_t line_capacity);
int process_runner_has_exited(ProcessRunner *runner);
int process_runner_exit_code(const ProcessRunner *runner);
void process_runner_stop(ProcessRunner *runner);

#endif
