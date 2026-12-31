#include "codex_monitor.h"
#include "config.h"
#include "event_adapter.h"
#include "process_runner.h"
#include "protocol.h"
#include "usb_hid.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

typedef struct HostLink {
    HostHidDevice device;
    HostHidFilter filter;
    uint8_t sequence;
    int timeout_ms;
    uint64_t next_reconnect_ms;
    unsigned int reconnect_delay_ms;
    int connected;
} HostLink;

typedef struct LogLink {
    uint8_t state;
} LogLink;

#ifdef _WIN32
static volatile LONG stop_requested = 0;

static BOOL WINAPI console_handler(DWORD control_type)
{
    if (control_type == CTRL_C_EVENT || control_type == CTRL_BREAK_EVENT ||
        control_type == CTRL_CLOSE_EVENT) {
        InterlockedExchange(&stop_requested, 1);
        return TRUE;
    }
    return FALSE;
}
#endif

static uint64_t monotonic_ms(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
#endif
}

static void sleep_ms(unsigned int milliseconds)
{
#ifdef _WIN32
    Sleep(milliseconds);
#else
    struct timespec requested;
    requested.tv_sec = (time_t)(milliseconds / 1000u);
    requested.tv_nsec = (long)(milliseconds % 1000u) * 1000000L;
    (void)nanosleep(&requested, NULL);
#endif
}

static int parse_u32(const char *text, unsigned long maximum,
                    unsigned long *value)
{
    char *end = NULL;
    unsigned long parsed;
    if (text == NULL || value == NULL || text[0] == '\0') return 0;
    parsed = strtoul(text, &end, 0);
    if (end == text || *end != '\0' || parsed > maximum) return 0;
    *value = parsed;
    return 1;
}

static int equals_ignore_case(const char *left, const char *right)
{
    while (*left != '\0' && *right != '\0') {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return 0;
        }
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static int parse_state(const char *text, uint8_t *state)
{
    unsigned long number;
    uint8_t i;
    if (parse_u32(text, CODEX_STATE_ABORTED, &number)) {
        *state = (uint8_t)number;
        return 1;
    }
    for (i = 0; i <= CODEX_STATE_ABORTED; ++i) {
        if (equals_ignore_case(text, protocol_state_name(i))) {
            *state = i;
            return 1;
        }
    }
    return 0;
}

static int parse_effect(const char *text, uint8_t *effect)
{
    unsigned long number;
    uint8_t i;
    if (parse_u32(text, CODEX_EFFECT_ALTERNATE, &number)) {
        *effect = (uint8_t)number;
        return 1;
    }
    for (i = 0; i <= CODEX_EFFECT_ALTERNATE; ++i) {
        if (equals_ignore_case(text, protocol_effect_name(i))) {
            *effect = i;
            return 1;
        }
    }
    return 0;
}

static int parse_beep(const char *text, uint8_t *pattern)
{
    unsigned long number;
    if (parse_u32(text, CODEX_BEEP_LONG, &number)) {
        *pattern = (uint8_t)number;
        return 1;
    }
    if (equals_ignore_case(text, "off")) *pattern = CODEX_BEEP_OFF;
    else if (equals_ignore_case(text, "short")) *pattern = CODEX_BEEP_SHORT;
    else if (equals_ignore_case(text, "double")) *pattern = CODEX_BEEP_DOUBLE;
    else if (equals_ignore_case(text, "long")) *pattern = CODEX_BEEP_LONG;
    else return 0;
    return 1;
}

static void default_filter(HostHidFilter *filter)
{
    memset(filter, 0, sizeof(*filter));
    filter->vid = CODEX_DEFAULT_VID;
    filter->pid = CODEX_DEFAULT_PID;
    filter->usage_page = CODEX_DEFAULT_USAGE_PAGE;
    filter->usage = CODEX_DEFAULT_USAGE;
}

static int parse_filter_options(int argc, char **argv, int start,
                                HostHidFilter *filter, int *device_requested)
{
    int i;
    unsigned long value;
    if (device_requested != NULL) *device_requested = 0;
    for (i = start; i < argc; ++i) {
        if (strcmp(argv[i], "--vid") == 0 && i + 1 < argc &&
            parse_u32(argv[++i], 0xFFFFu, &value)) filter->vid = (uint16_t)value;
        else if (strcmp(argv[i], "--pid") == 0 && i + 1 < argc &&
                 parse_u32(argv[++i], 0xFFFFu, &value)) filter->pid = (uint16_t)value;
        else if (strcmp(argv[i], "--usage-page") == 0 && i + 1 < argc &&
                 parse_u32(argv[++i], 0xFFFFu, &value)) filter->usage_page = (uint16_t)value;
        else if (strcmp(argv[i], "--usage") == 0 && i + 1 < argc &&
                 parse_u32(argv[++i], 0xFFFFu, &value)) filter->usage = (uint16_t)value;
        else if (strcmp(argv[i], "--path") == 0 && i + 1 < argc) filter->path = argv[++i];
        else if (strcmp(argv[i], "--device") == 0 && device_requested != NULL) *device_requested = 1;
        else if (strcmp(argv[i], "--no-device") == 0 && device_requested != NULL) *device_requested = 0;
    }
    return 0;
}

static int open_host_link(HostLink *link, const HostHidFilter *filter)
{
    memset(link, 0, sizeof(*link));
    link->filter = *filter;
    link->timeout_ms = CODEX_DEFAULT_HID_TIMEOUT_MS;
    if (host_hid_open(&link->device, filter) != 0) {
        fprintf(stderr, "HID open failed: %s\n", host_hid_last_error());
        return -1;
    }
    link->connected = 1;
    link->reconnect_delay_ms = 1000u;
    return 0;
}

static void host_link_mark_down(HostLink *link)
{
    if (link == NULL) return;
    host_hid_close(&link->device);
    link->connected = 0;
    link->next_reconnect_ms = monotonic_ms() + link->reconnect_delay_ms;
    if (link->reconnect_delay_ms < 5000u) {
        link->reconnect_delay_ms *= 2u;
        if (link->reconnect_delay_ms > 5000u) link->reconnect_delay_ms = 5000u;
    }
}

static int host_link_prepare(HostLink *link)
{
    uint64_t now;
    if (link == NULL) return -1;
    if (link->connected) return 0;
    now = monotonic_ms();
    if (now < link->next_reconnect_ms) return -1;
    if (host_hid_open(&link->device, &link->filter) == 0) {
        link->connected = 1;
        link->reconnect_delay_ms = 1000u;
        return 0;
    }
    host_link_mark_down(link);
    return -1;
}

static int host_link_send(void *context, uint8_t command,
                          const uint8_t *data, uint8_t data_length)
{
    HostLink *link = (HostLink *)context;
    CodexPacket request;
    CodexPacket response;
    CodexResponse decoded;
    uint8_t sequence;
    if (link == NULL || host_link_prepare(link) != 0) return -1;
    sequence = link->sequence++;
    if (!protocol_make_request(command, sequence, data, data_length, &request) ||
        host_hid_request(&link->device, &request, &response, link->timeout_ms) != 0 ||
        !protocol_decode_response(response.bytes, CODEX_REPORT_SIZE, sequence,
                                  command, &decoded)) {
        host_link_mark_down(link);
        fprintf(stderr, "HID request %s failed: %s\n",
                protocol_command_name(command), host_hid_last_error());
        return -1;
    }
    if (decoded.status != CODEX_STATUS_OK) {
        fprintf(stderr, "%s rejected: %s\n", protocol_command_name(command),
                protocol_status_name(decoded.status));
        return -1;
    }
    return 0;
}

static int host_link_request(HostLink *link, uint8_t command,
                             const uint8_t *data, uint8_t data_length,
                             CodexResponse *out_response)
{
    CodexPacket request;
    CodexPacket response;
    uint8_t sequence;
    if (link == NULL || out_response == NULL) return -1;
    if (host_link_prepare(link) != 0) return -1;
    sequence = link->sequence++;
    if (!protocol_make_request(command, sequence, data, data_length, &request) ||
        host_hid_request(&link->device, &request, &response, link->timeout_ms) != 0 ||
        !protocol_decode_response(response.bytes, CODEX_REPORT_SIZE, sequence,
                                  command, out_response)) {
        host_link_mark_down(link);
        fprintf(stderr, "HID request %s failed: %s\n",
                protocol_command_name(command), host_hid_last_error());
        return -1;
    }
    return out_response->status == CODEX_STATUS_OK ? 0 : -1;
}

static int log_link_send(void *context, uint8_t command,
                         const uint8_t *data, uint8_t data_length)
{
    LogLink *link = (LogLink *)context;
    printf("SIM TX %-18s", protocol_command_name(command));
    if (command == CODEX_CMD_SET_STATE && data_length == 1u) {
        printf(" state=%s", protocol_state_name(data[0]));
        link->state = data[0];
    } else if (command == CODEX_CMD_SET_TEXT && data_length > 1u) {
        printf(" line=%u text=\"%.*s\"", data[0], (int)(data_length - 1u),
               (const char *)&data[1]);
    } else if (command == CODEX_CMD_SET_LED_EFFECT && data_length >= 1u) {
        printf(" effect=%s", protocol_effect_name(data[0]));
    }
    putchar('\n');
    return 0;
}

static int run_lines(CodexMonitor *monitor, FILE *input)
{
    char line[4096];
    uint64_t now = monotonic_ms();
    while (fgets(line, sizeof(line), input) != NULL) {
        size_t length = strlen(line);
        while (length > 0 && (line[length - 1u] == '\n' || line[length - 1u] == '\r')) {
            line[--length] = '\0';
        }
        (void)codex_monitor_process_line(monitor, line, now);
        (void)codex_monitor_tick(monitor, now);
        now += 100u;
    }
    (void)codex_monitor_tick(monitor, now + CODEX_HEARTBEAT_INTERVAL_MS);
    return 0;
}

static int run_builtin_simulation(CodexMonitor *monitor)
{
    static const char *const events[] = {
        "{\"type\":\"turn.started\"}",
        "{\"type\":\"item.started\",\"item\":{\"type\":\"file_change\",\"changes\":[{\"path\":\"src/main.c\"}]}}",
        "{\"type\":\"item.started\",\"item\":{\"type\":\"command_execution\",\"command\":\"ctest --output-on-failure\"}}",
        "{\"type\":\"turn.completed\"}"
    };
    size_t i;
    uint64_t now = monotonic_ms();
    for (i = 0; i < sizeof(events) / sizeof(events[0]); ++i) {
        (void)codex_monitor_process_line(monitor, events[i], now);
        now += 1200u;
        (void)codex_monitor_tick(monitor, now);
    }
    return 0;
}

static int run_monitor(int argc, char **argv, int replay_default)
{
    HostHidFilter filter;
    HostLink host_link;
    LogLink log_link;
    CodexMonitor monitor;
    int device_requested = replay_default ? 0 : 1;
    int no_device = 0;
    const char *replay_path = NULL;
    const char *prompt = NULL;
    const char *executable = "codex";
    int i;
    default_filter(&filter);
    parse_filter_options(argc, argv, 2, &filter, &device_requested);
    if (replay_default && argc >= 3 && argv[2][0] != '-') {
        replay_path = argv[2];
    }
    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--no-device") == 0) no_device = 1;
        else if (strcmp(argv[i], "--replay") == 0 && i + 1 < argc) replay_path = argv[++i];
        else if (strcmp(argv[i], "--prompt") == 0 && i + 1 < argc) prompt = argv[++i];
        else if (strcmp(argv[i], "--codex") == 0 && i + 1 < argc) executable = argv[++i];
    }
    if (no_device) device_requested = 0;
    if (device_requested) {
        if (host_hid_init() != 0) {
            fprintf(stderr, "HIDAPI is not available in this build.\n");
            return 1;
        }
        if (open_host_link(&host_link, &filter) != 0) {
            host_hid_exit();
            return 1;
        }
        codex_monitor_init(&monitor, host_link_send, &host_link);
    } else {
        memset(&log_link, 0, sizeof(log_link));
        codex_monitor_init(&monitor, log_link_send, &log_link);
    }
    if (codex_monitor_start(&monitor, monotonic_ms()) != 0) {
        fprintf(stderr, "monitor handshake failed\n");
        if (device_requested) {
            host_hid_close(&host_link.device);
            host_hid_exit();
        }
        return 1;
    }
    if (replay_path != NULL) {
        FILE *input = fopen(replay_path, "rb");
        int result;
        if (input == NULL) {
            fprintf(stderr, "cannot open replay file: %s\n", replay_path);
            if (device_requested) {
                host_hid_close(&host_link.device);
                host_hid_exit();
            }
            return 1;
        }
        result = run_lines(&monitor, input);
        fclose(input);
        if (device_requested) {
            host_hid_close(&host_link.device);
            host_hid_exit();
        }
        return result;
    }
    if (replay_default && prompt == NULL) {
        int result = run_builtin_simulation(&monitor);
        if (device_requested) {
            host_hid_close(&host_link.device);
            host_hid_exit();
        }
        return result;
    }
    if (prompt == NULL) {
        fprintf(stderr, "monitor requires --prompt, --replay, or --simulate\n");
        if (device_requested) {
            host_hid_close(&host_link.device);
            host_hid_exit();
        }
        return 2;
    }
#ifdef _WIN32
    {
        ProcessRunner runner;
        char line[4096];
        int poll_result;
        InterlockedExchange(&stop_requested, 0);
        (void)SetConsoleCtrlHandler(console_handler, TRUE);
        if (process_runner_start(&runner, executable, prompt) != 0) {
            fprintf(stderr, "cannot start Codex process\n");
            (void)SetConsoleCtrlHandler(console_handler, FALSE);
            if (device_requested) {
                host_hid_close(&host_link.device);
                host_hid_exit();
            }
            return 1;
        }
        for (;;) {
            uint64_t now = monotonic_ms();
            if (stop_requested) break;
            poll_result = process_runner_poll_stdout_line(&runner, line, sizeof(line));
            if (poll_result > 0) (void)codex_monitor_process_line(&monitor, line, now);
            else if (poll_result < 0) break;
            (void)codex_monitor_tick(&monitor, now);
            sleep_ms(20u);
        }
        process_runner_stop(&runner);
        (void)SetConsoleCtrlHandler(console_handler, FALSE);
    }
#else
    fprintf(stderr, "Codex process monitoring is implemented for Windows; use --replay or --simulate here.\n");
#endif
    if (device_requested) {
        host_hid_close(&host_link.device);
        host_hid_exit();
    }
    return 0;
}

static int device_command(int argc, char **argv)
{
    HostHidFilter filter;
    HostLink link;
    CodexResponse response;
    unsigned long value[8];
    uint8_t state, effect, pattern;
    uint8_t data[CODEX_REPORT_DATA_SIZE];
    int command_result = 0;
    const char *command = argv[1];
    default_filter(&filter);
    parse_filter_options(argc, argv, 2, &filter, NULL);
    if (host_hid_init() != 0) return 1;
    if (open_host_link(&link, &filter) != 0) {
        host_hid_exit();
        return 1;
    }
    memset(data, 0, sizeof(data));
    if (strcmp(command, "version") == 0) {
        if (host_link_request(&link, CODEX_CMD_GET_VERSION, NULL, 0, &response) == 0 &&
            response.result_length >= 6u) {
            printf("protocol=%u.%u firmware=%u.%u.%u led_count=%u\n",
                   response.result[0], response.result[1], response.result[2],
                   response.result[3], response.result[4], response.result[5]);
        } else command_result = 1;
    } else if (strcmp(command, "status") == 0) {
        if (host_link_request(&link, CODEX_CMD_GET_STATUS, NULL, 0, &response) == 0 &&
            response.result_length >= 6u) {
            printf("state=%s link_up=%u mute=%u brightness=%u effect=%s buzzer_on=%u\n",
                   protocol_state_name(response.result[0]), response.result[1],
                   response.result[2], response.result[3],
                   protocol_effect_name(response.result[4]), response.result[5]);
        } else command_result = 1;
    } else if (strcmp(command, "set-state") == 0 && argc >= 3 && parse_state(argv[2], &state)) {
        data[0] = state;
        command_result = host_link_send(&link, CODEX_CMD_SET_STATE, data, 1) == 0 ? 0 : 1;
    } else if (strcmp(command, "text") == 0 && argc >= 4) {
        event_adapter_ascii_copy((char *)&data[1], CODEX_TEXT_MAX + 1u, argv[3]);
        data[0] = equals_ignore_case(argv[2], "time") ? 1u : 0u;
        command_result = host_link_send(&link, CODEX_CMD_SET_TEXT, data,
                                        (uint8_t)(1u + strlen((char *)&data[1]))) == 0 ? 0 : 1;
    } else if (strcmp(command, "rgb") == 0 && argc >= 6 &&
               parse_u32(argv[2], CODEX_LED_COUNT - 1u, &value[0]) && parse_u32(argv[3], 255u, &value[1]) &&
               parse_u32(argv[4], 255u, &value[2]) && parse_u32(argv[5], 255u, &value[3])) {
        data[0] = (uint8_t)value[0]; data[1] = (uint8_t)value[1];
        data[2] = (uint8_t)value[2]; data[3] = (uint8_t)value[3];
        command_result = host_link_send(&link, CODEX_CMD_SET_LED_RGB, data, 4) == 0 ? 0 : 1;
    } else if (strcmp(command, "led-all") == 0) {
        unsigned int i;
        const unsigned int bytes = CODEX_LED_COUNT * 3u;
        command_result = 0;
        if (argc < (int)(2u + bytes)) command_result = 2;
        for (i = 0; command_result == 0 && i < bytes; ++i) {
            unsigned long channel;
            if (!parse_u32(argv[2u + i], 255u, &channel)) command_result = 2;
            else data[i] = (uint8_t)channel;
        }
        if (command_result == 0 &&
            host_link_send(&link, CODEX_CMD_SET_LED_ALL, data, (uint8_t)bytes) != 0) {
            command_result = 1;
        }
        if (command_result == 2) fprintf(stderr, "led-all requires eight RGB triples\n");
    } else if (strcmp(command, "effect") == 0 && argc >= 9 && parse_effect(argv[2], &effect) &&
               parse_u32(argv[3], 255u, &value[0]) && parse_u32(argv[4], 255u, &value[1]) &&
               parse_u32(argv[5], 255u, &value[2]) && parse_u32(argv[6], 255u, &value[3]) &&
               parse_u32(argv[7], 255u, &value[4]) && parse_u32(argv[8], 255u, &value[5])) {
        data[0] = effect; data[1] = (uint8_t)value[0]; data[2] = (uint8_t)value[1];
        data[3] = (uint8_t)value[2]; data[4] = (uint8_t)value[3];
        data[5] = (uint8_t)value[4];
        data[6] = (uint8_t)value[5];
        command_result = host_link_send(&link, CODEX_CMD_SET_LED_EFFECT, data, 7) == 0 ? 0 : 1;
    } else if (strcmp(command, "brightness") == 0 && argc >= 3 && parse_u32(argv[2], 255u, &value[0])) {
        data[0] = (uint8_t)value[0];
        command_result = host_link_send(&link, CODEX_CMD_SET_LED_BRIGHTNESS, data, 1) == 0 ? 0 : 1;
    } else if (strcmp(command, "beep") == 0 && argc >= 3 && parse_beep(argv[2], &pattern)) {
        data[0] = pattern;
        command_result = host_link_send(&link, CODEX_CMD_SET_BUZZER, data, 1) == 0 ? 0 : 1;
    } else if (strcmp(command, "mute") == 0 && argc >= 3 && parse_u32(argv[2], 1u, &value[0])) {
        data[0] = (uint8_t)value[0];
        command_result = host_link_send(&link, CODEX_CMD_SET_MUTE, data, 1) == 0 ? 0 : 1;
    } else if (strcmp(command, "heartbeat") == 0) {
        command_result = host_link_send(&link, CODEX_CMD_HEARTBEAT, NULL, 0) == 0 ? 0 : 1;
    } else if (strcmp(command, "stress") == 0) {
        unsigned long requested = 1000u;
        unsigned long passed = 0u;
        uint64_t started = monotonic_ms();
        if (argc >= 3 && argv[2][0] != '\0' && argv[2][0] != '-' &&
            !parse_u32(argv[2], 1000000u, &requested)) {
            fprintf(stderr, "invalid stress count\n");
            command_result = 2;
        } else {
            while (passed < requested) {
                uint8_t stress_command = (passed % 2u) == 0u ?
                    CODEX_CMD_GET_STATUS : CODEX_CMD_HEARTBEAT;
                if (host_link_request(&link, stress_command, NULL, 0, &response) != 0) {
                    command_result = 1;
                    break;
                }
                ++passed;
            }
            printf("stress_requests=%lu passed=%lu elapsed_ms=%llu\n",
                   requested, passed,
                   (unsigned long long)(monotonic_ms() - started));
        }
    } else {
        fprintf(stderr, "invalid arguments for %s\n", command);
        host_hid_close(&link.device);
        host_hid_exit();
        return 2;
    }
    host_hid_close(&link.device);
    host_hid_exit();
    return command_result;
}

static void print_usage(const char *program)
{
    printf("Usage: %s <command> [args] [--vid N --pid N --path PATH]\n", program);
    printf("  list | version | status | set-state STATE | text detail|time TEXT\n");
    printf("  rgb INDEX R G B | effect EFFECT R G B BRIGHTNESS SPEED REPEAT\n");
    printf("  led-all R0 G0 B0 ... R7 G7 B7\n");
    printf("  brightness N | beep off|short|double|long | mute 0|1 | heartbeat | stress [COUNT]\n");
    printf("  monitor --prompt TEXT [--codex codex] [--no-device]\n");
    printf("  replay FILE [--device] | simulate [--device]\n");
    printf("Default HID filter: vid=0x%04X pid=0x%04X usage_page=0x%04X usage=0x%04X\n",
           CODEX_DEFAULT_VID, CODEX_DEFAULT_PID, CODEX_DEFAULT_USAGE_PAGE, CODEX_DEFAULT_USAGE);
}

int main(int argc, char **argv)
{
    HostHidFilter filter;
    if (argc < 2 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "help") == 0) {
        print_usage(argv[0]);
        return argc < 2 ? 2 : 0;
    }
    if (strcmp(argv[1], "list") == 0) {
        default_filter(&filter);
        parse_filter_options(argc, argv, 2, &filter, NULL);
        if (host_hid_init() != 0) {
            fprintf(stderr, "HIDAPI is not available in this build.\n");
            return 1;
        }
        (void)host_hid_list(&filter, stdout);
        host_hid_exit();
        return 0;
    }
    if (strcmp(argv[1], "simulate") == 0) return run_monitor(argc, argv, 1);
    if (strcmp(argv[1], "replay") == 0) return run_monitor(argc, argv, 1);
    if (strcmp(argv[1], "monitor") == 0) return run_monitor(argc, argv, 0);
    return device_command(argc, argv);
}
