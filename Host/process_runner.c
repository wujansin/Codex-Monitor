#include "process_runner.h"

#include <string.h>

#ifdef _WIN32

#include <process.h>
#include <stdio.h>
#include <windows.h>

static int utf8_to_wide(const char *input, wchar_t *output, int capacity)
{
    int result;
    if (input == NULL || output == NULL || capacity <= 0) {
        return 0;
    }
    result = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input, -1,
                                 output, capacity);
    if (result == 0) {
        result = MultiByteToWideChar(CP_ACP, 0, input, -1, output, capacity);
    }
    return result;
}

static int append_wide(wchar_t *buffer, size_t capacity, size_t *length,
                       wchar_t ch)
{
    if (*length + 1u >= capacity) {
        return 0;
    }
    buffer[(*length)++] = ch;
    buffer[*length] = L'\0';
    return 1;
}

/* CommandLineToArgvW-compatible quoting: no shell is involved. */
static int append_quoted_argument(wchar_t *buffer, size_t capacity,
                                  size_t *length, const wchar_t *argument)
{
    size_t backslashes = 0;
    const wchar_t *p;
    if (!append_wide(buffer, capacity, length, L'"')) {
        return 0;
    }
    for (p = argument; *p != L'\0'; ++p) {
        if (*p == L'\\') {
            ++backslashes;
            continue;
        }
        if (*p == L'"') {
            size_t i;
            for (i = 0; i < backslashes * 2u + 1u; ++i) {
                if (!append_wide(buffer, capacity, length, L'\\')) {
                    return 0;
                }
            }
            if (!append_wide(buffer, capacity, length, L'"')) {
                return 0;
            }
            backslashes = 0;
            continue;
        }
        {
            size_t i;
            for (i = 0; i < backslashes; ++i) {
                if (!append_wide(buffer, capacity, length, L'\\')) {
                    return 0;
                }
            }
        }
        backslashes = 0;
        if (!append_wide(buffer, capacity, length, *p)) {
            return 0;
        }
    }
    {
        size_t trailing_backslashes = backslashes;
        size_t i;
        for (i = 0; i < trailing_backslashes * 2u; ++i) {
            if (!append_wide(buffer, capacity, length, L'\\')) {
                return 0;
            }
        }
    }
    return append_wide(buffer, capacity, length, L'"');
}

static unsigned __stdcall stderr_thread_main(void *argument)
{
    ProcessRunner *runner = (ProcessRunner *)argument;
    HANDLE read_handle = (HANDLE)runner->stderr_read;
    char buffer[512];
    DWORD read_count;
    while (ReadFile(read_handle, buffer, sizeof(buffer), &read_count, NULL) &&
           read_count > 0) {
        (void)fwrite(buffer, 1, read_count, stderr);
        (void)fflush(stderr);
    }
    return 0;
}

static void refresh_exit_state(ProcessRunner *runner)
{
    DWORD code;
    if (runner == NULL || runner->process_handle == NULL || runner->exited) {
        return;
    }
    if (WaitForSingleObject((HANDLE)runner->process_handle, 0) == WAIT_OBJECT_0) {
        if (GetExitCodeProcess((HANDLE)runner->process_handle, &code)) {
            runner->exit_code = (int)code;
        }
        runner->exited = 1;
    }
}

int process_runner_start(ProcessRunner *runner, const char *executable_utf8,
                         const char *prompt_utf8)
{
    SECURITY_ATTRIBUTES security;
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    HANDLE stdout_write = NULL;
    HANDLE stderr_write = NULL;
    wchar_t executable[1024];
    wchar_t prompt[3072];
    wchar_t command_line[4096];
    size_t command_length = 0;
    uintptr_t thread;

    if (runner == NULL || executable_utf8 == NULL || prompt_utf8 == NULL ||
        !utf8_to_wide(executable_utf8, executable,
                      (int)(sizeof(executable) / sizeof(executable[0]))) ||
        !utf8_to_wide(prompt_utf8, prompt,
                      (int)(sizeof(prompt) / sizeof(prompt[0])))) {
        return -1;
    }
    memset(runner, 0, sizeof(*runner));
    memset(&security, 0, sizeof(security));
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    memset(&process, 0, sizeof(process));
    if (!CreatePipe((HANDLE *)&runner->stdout_read, &stdout_write, &security, 0) ||
        !CreatePipe((HANDLE *)&runner->stderr_read, &stderr_write, &security, 0)) {
        if (runner->stdout_read != NULL) CloseHandle((HANDLE)runner->stdout_read);
        if (runner->stderr_read != NULL) CloseHandle((HANDLE)runner->stderr_read);
        return -1;
    }
    (void)SetHandleInformation((HANDLE)runner->stdout_read, HANDLE_FLAG_INHERIT, 0);
    (void)SetHandleInformation((HANDLE)runner->stderr_read, HANDLE_FLAG_INHERIT, 0);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = stdout_write;
    startup.hStdError = stderr_write;
    if (!append_quoted_argument(command_line, sizeof(command_line) / sizeof(command_line[0]),
                                &command_length, executable) ||
        !append_wide(command_line, sizeof(command_line) / sizeof(command_line[0]),
                     &command_length, L' ') ||
        !append_quoted_argument(command_line, sizeof(command_line) / sizeof(command_line[0]),
                                &command_length, L"exec") ||
        !append_wide(command_line, sizeof(command_line) / sizeof(command_line[0]),
                     &command_length, L' ') ||
        !append_quoted_argument(command_line, sizeof(command_line) / sizeof(command_line[0]),
                                &command_length, L"--json") ||
        !append_wide(command_line, sizeof(command_line) / sizeof(command_line[0]),
                     &command_length, L' ') ||
        !append_quoted_argument(command_line, sizeof(command_line) / sizeof(command_line[0]),
                                &command_length, prompt)) {
        CloseHandle(stdout_write);
        CloseHandle(stderr_write);
        CloseHandle((HANDLE)runner->stdout_read);
        CloseHandle((HANDLE)runner->stderr_read);
        memset(runner, 0, sizeof(*runner));
        return -1;
    }
    if (!CreateProcessW(NULL, command_line, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        NULL, NULL, &startup, &process)) {
        CloseHandle(stdout_write);
        CloseHandle(stderr_write);
        CloseHandle((HANDLE)runner->stdout_read);
        CloseHandle((HANDLE)runner->stderr_read);
        memset(runner, 0, sizeof(*runner));
        return -1;
    }
    CloseHandle(stdout_write);
    CloseHandle(stderr_write);
    CloseHandle(process.hThread);
    runner->process_handle = process.hProcess;
    runner->started = 1;
    thread = _beginthreadex(NULL, 0, stderr_thread_main, runner, 0, NULL);
    if (thread == 0) {
        process_runner_stop(runner);
        return -1;
    }
    runner->stderr_thread = (void *)thread;
    return 0;
}

static int extract_line(ProcessRunner *runner, char *line, size_t capacity)
{
    size_t i;
    size_t line_length;
    if (runner->stdout_length == 0 || line == NULL || capacity == 0) {
        return 0;
    }
    for (i = 0; i < runner->stdout_length; ++i) {
        if (runner->stdout_buffer[i] == '\n') {
            line_length = i;
            if (line_length > 0 && runner->stdout_buffer[line_length - 1u] == '\r') {
                --line_length;
            }
            if (line_length >= capacity) {
                line_length = capacity - 1u;
            }
            memcpy(line, runner->stdout_buffer, line_length);
            line[line_length] = '\0';
            memmove(runner->stdout_buffer, &runner->stdout_buffer[i + 1u],
                    runner->stdout_length - i - 1u);
            runner->stdout_length -= i + 1u;
            return 1;
        }
    }
    return 0;
}

int process_runner_poll_stdout_line(ProcessRunner *runner, char *line,
                                    size_t line_capacity)
{
    HANDLE read_handle;
    DWORD available = 0;
    DWORD read_count = 0;
    char buffer[512];
    if (runner == NULL || !runner->started) {
        return -1;
    }
    if (extract_line(runner, line, line_capacity)) {
        return 1;
    }
    refresh_exit_state(runner);
    read_handle = (HANDLE)runner->stdout_read;
    if (PeekNamedPipe(read_handle, NULL, 0, NULL, &available, NULL) && available > 0) {
        DWORD capacity = (DWORD)sizeof(buffer);
        if (available < capacity) capacity = available;
        if (ReadFile(read_handle, buffer, capacity, &read_count, NULL) && read_count > 0) {
            size_t copy_count = read_count;
            if (copy_count > sizeof(runner->stdout_buffer) - runner->stdout_length) {
                copy_count = sizeof(runner->stdout_buffer) - runner->stdout_length;
            }
            memcpy(&runner->stdout_buffer[runner->stdout_length], buffer, copy_count);
            runner->stdout_length += copy_count;
            if (extract_line(runner, line, line_capacity)) return 1;
        }
    }
    if (runner->exited && runner->stdout_length > 0) {
        size_t length = runner->stdout_length;
        if (length >= line_capacity) length = line_capacity - 1u;
        memcpy(line, runner->stdout_buffer, length);
        line[length] = '\0';
        runner->stdout_length = 0;
        return 1;
    }
    return runner->exited ? -1 : 0;
}

int process_runner_has_exited(ProcessRunner *runner)
{
    if (runner == NULL || !runner->started) return 1;
    refresh_exit_state(runner);
    return runner->exited;
}

int process_runner_exit_code(const ProcessRunner *runner)
{
    return runner == NULL ? -1 : runner->exit_code;
}

void process_runner_stop(ProcessRunner *runner)
{
    if (runner == NULL) return;
    if (runner->process_handle != NULL) {
        refresh_exit_state(runner);
        if (!runner->exited) {
            (void)TerminateProcess((HANDLE)runner->process_handle, 1);
            (void)WaitForSingleObject((HANDLE)runner->process_handle, 3000);
        }
        CloseHandle((HANDLE)runner->process_handle);
    }
    if (runner->stderr_thread != NULL) {
        (void)WaitForSingleObject((HANDLE)runner->stderr_thread, 3000);
        CloseHandle((HANDLE)runner->stderr_thread);
    }
    if (runner->stdout_read != NULL) CloseHandle((HANDLE)runner->stdout_read);
    if (runner->stderr_read != NULL) CloseHandle((HANDLE)runner->stderr_read);
    memset(runner, 0, sizeof(*runner));
}

#else

int process_runner_start(ProcessRunner *runner, const char *executable_utf8,
                         const char *prompt_utf8)
{
    (void)runner;
    (void)executable_utf8;
    (void)prompt_utf8;
    return -1;
}

int process_runner_poll_stdout_line(ProcessRunner *runner, char *line,
                                    size_t line_capacity)
{
    (void)runner;
    (void)line;
    (void)line_capacity;
    return -1;
}

int process_runner_has_exited(ProcessRunner *runner)
{
    (void)runner;
    return 1;
}

int process_runner_exit_code(const ProcessRunner *runner)
{
    (void)runner;
    return -1;
}

void process_runner_stop(ProcessRunner *runner)
{
    if (runner != NULL) memset(runner, 0, sizeof(*runner));
}

#endif
