#include "event_adapter.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CODEX_HAVE_CJSON
#define CODEX_HAVE_CJSON 0
#endif

#if CODEX_HAVE_CJSON
#if defined(__has_include)
#if __has_include(<cjson/cJSON.h>)
#include <cjson/cJSON.h>
#else
#include <cJSON.h>
#endif
#else
#include <cjson/cJSON.h>
#endif
#endif

static void event_clear(CodexEvent *event)
{
    if (event == NULL) {
        return;
    }
    memset(event, 0, sizeof(*event));
    event->kind = CODEX_EVENT_UNKNOWN;
    event->success = true;
    event->exit_code = -1;
}

void event_adapter_ascii_copy(char *out, size_t out_capacity,
                              const char *input)
{
    size_t i = 0;
    if (out == NULL || out_capacity == 0) {
        return;
    }
    if (input == NULL) {
        out[0] = '\0';
        return;
    }
    while (input[i] != '\0' && i + 1u < out_capacity) {
        unsigned char ch = (unsigned char)input[i];
        out[i] = (char)((ch >= 0x20u && ch <= 0x7Eu) ? ch : '?');
        ++i;
    }
    out[i] = '\0';
}

static bool contains_case_insensitive(const char *text, const char *needle)
{
    size_t needle_length;
    const char *p;
    if (text == NULL || needle == NULL) {
        return false;
    }
    needle_length = strlen(needle);
    if (needle_length == 0) {
        return true;
    }
    for (p = text; *p != '\0'; ++p) {
        size_t i;
        for (i = 0; i < needle_length && p[i] != '\0'; ++i) {
            if (tolower((unsigned char)p[i]) !=
                tolower((unsigned char)needle[i])) {
                break;
            }
        }
        if (i == needle_length) {
            return true;
        }
    }
    return false;
}

bool event_adapter_is_test_command(const char *command)
{
    static const char *const needles[] = {
        "test", "pytest", "ctest", "npm test", "cargo test",
        "go test", "dotnet test", "make test", "mvn test"
    };
    size_t i;
    if (command == NULL) {
        return false;
    }
    for (i = 0; i < sizeof(needles) / sizeof(needles[0]); ++i) {
        if (contains_case_insensitive(command, needles[i])) {
            return true;
        }
    }
    return false;
}

/* This fallback parser deliberately extracts only the fields needed for the
 * state mapping. It is bounded, rejects no unknown fields, and never executes
 * a command found in JSON. A cJSON-backed path is available in CMake builds
 * where cJSON is installed; this path keeps simulate/replay dependency-free. */
static const char *find_json_key(const char *json, const char *key)
{
    char needle[64];
    int written;
    if (json == NULL || key == NULL) {
        return NULL;
    }
    written = snprintf(needle, sizeof(needle), "\"%s\"", key);
    if (written < 0 || (size_t)written >= sizeof(needle)) {
        return NULL;
    }
    return strstr(json, needle);
}

static bool json_get_string_from(const char *json, const char *key,
                                 char *out, size_t out_capacity)
{
    const char *p = find_json_key(json, key);
    size_t length = 0;
    if (out == NULL || out_capacity == 0) {
        return false;
    }
    out[0] = '\0';
    if (p == NULL) {
        return false;
    }
    p = strchr(p + 1, ':');
    if (p == NULL) {
        return false;
    }
    ++p;
    while (*p != '\0' && isspace((unsigned char)*p)) {
        ++p;
    }
    if (*p != '\"') {
        return false;
    }
    ++p;
    while (*p != '\0' && *p != '\"' && length + 1u < out_capacity) {
        if (*p == '\\' && p[1] != '\0') {
            ++p;
            switch (*p) {
            case 'n': out[length++] = '\n'; break;
            case 'r': out[length++] = '\r'; break;
            case 't': out[length++] = '\t'; break;
            default: out[length++] = *p; break;
            }
        } else {
            out[length++] = *p;
        }
        ++p;
    }
    out[length] = '\0';
    return *p == '\"';
}

static bool json_get_int_from(const char *json, const char *key, int *out)
{
    const char *p = find_json_key(json, key);
    char *end = NULL;
    long value;
    if (p == NULL || out == NULL) {
        return false;
    }
    p = strchr(p + 1, ':');
    if (p == NULL) {
        return false;
    }
    ++p;
    while (*p != '\0' && isspace((unsigned char)*p)) {
        ++p;
    }
    if (strncmp(p, "null", 4) == 0) {
        return false;
    }
    value = strtol(p, &end, 10);
    if (end == p) {
        return false;
    }
    *out = (int)value;
    return true;
}

static bool json_has(const char *json, const char *token)
{
    return json != NULL && token != NULL && strstr(json, token) != NULL;
}

static const char *item_json(const char *json)
{
    const char *item = find_json_key(json, "item");
    return item == NULL ? json : item;
}

static int parse_line_fallback(const char *json_line, CodexEvent *event)
{
    char type[64];
    char item_type[64];
    char command[CODEX_EVENT_TEXT_CAP];
    int exit_code;
    const char *item;

    if (!json_get_string_from(json_line, "type", type, sizeof(type))) {
        return 0;
    }
    if (strcmp(type, "turn.started") == 0) {
        event->kind = CODEX_EVENT_TURN_STARTED;
        strcpy(event->summary, "Turn started");
        return 1;
    }
    if (strcmp(type, "turn.completed") == 0) {
        event->kind = CODEX_EVENT_TURN_COMPLETED;
        if (json_has(json_line, "\"status\":\"failed\"")) {
            event->kind = CODEX_EVENT_TURN_FAILED;
            event->success = false;
            strcpy(event->summary, "Turn failed");
        } else {
            strcpy(event->summary, "Turn completed");
        }
        return 1;
    }
    if (strcmp(type, "turn.aborted") == 0 || strcmp(type, "turn_aborted") == 0) {
        event->kind = CODEX_EVENT_TURN_ABORTED;
        event->success = false;
        strcpy(event->summary, "Turn aborted");
        return 1;
    }
    if (strcmp(type, "turn.failed") == 0 || strcmp(type, "error") == 0) {
        event->kind = CODEX_EVENT_TURN_FAILED;
        event->success = false;
        strcpy(event->summary, "Turn failed");
        (void)json_get_string_from(json_line, "message", event->summary,
                                   sizeof(event->summary));
        return 1;
    }
    if (contains_case_insensitive(type, "approval")) {
        event->kind = CODEX_EVENT_APPROVAL;
        strcpy(event->summary, "Approval required");
        (void)json_get_string_from(json_line, "reason", event->summary,
                                   sizeof(event->summary));
        return 1;
    }
    if (strcmp(type, "item.started") != 0 &&
        strcmp(type, "item.updated") != 0 &&
        strcmp(type, "item.completed") != 0) {
        return 0;
    }

    item = item_json(json_line);
    if (!json_get_string_from(item, "type", item_type, sizeof(item_type))) {
        (void)json_get_string_from(item, "item_type", item_type,
                                   sizeof(item_type));
    }
    if (contains_case_insensitive(item_type, "approval")) {
        event->kind = CODEX_EVENT_APPROVAL;
        strcpy(event->summary, "Approval required");
        return 1;
    }
    if (strcmp(item_type, "command_execution") == 0) {
        event->kind = CODEX_EVENT_COMMAND;
        command[0] = '\0';
        (void)json_get_string_from(item, "command", command, sizeof(command));
        event_adapter_ascii_copy(event->summary, sizeof(event->summary), command);
        event->is_test_command = event_adapter_is_test_command(command);
        if (json_get_int_from(item, "exit_code", &exit_code)) {
            event->exit_code = exit_code;
        }
        return 1;
    }
    if (strcmp(item_type, "file_change") == 0) {
        event->kind = CODEX_EVENT_FILE_CHANGED;
        (void)json_get_string_from(item, "path", event->path,
                                   sizeof(event->path));
        if (event->path[0] != '\0') {
            snprintf(event->summary, sizeof(event->summary), "Changed %.*s",
                     (int)(sizeof(event->summary) - 9u), event->path);
        } else {
            strcpy(event->summary, "File changed");
        }
        return 1;
    }
    return 0;
}

#if CODEX_HAVE_CJSON
static int parse_line_cjson(const char *json_line, CodexEvent *event)
{
    cJSON *root = cJSON_Parse(json_line);
    cJSON *item;
    cJSON *value;
    const char *type;
    if (root == NULL) {
        return 0;
    }
    value = cJSON_GetObjectItemCaseSensitive(root, "type");
    type = cJSON_IsString(value) ? value->valuestring : NULL;
    if (type == NULL) {
        cJSON_Delete(root);
        return 0;
    }
    if (strcmp(type, "turn.started") == 0) {
        event->kind = CODEX_EVENT_TURN_STARTED;
        strcpy(event->summary, "Turn started");
    } else if (strcmp(type, "turn.completed") == 0) {
        event->kind = CODEX_EVENT_TURN_COMPLETED;
        strcpy(event->summary, "Turn completed");
        value = cJSON_GetObjectItemCaseSensitive(root, "status");
        if (cJSON_IsString(value) && strcmp(value->valuestring, "failed") == 0) {
            event->kind = CODEX_EVENT_TURN_FAILED;
            event->success = false;
            strcpy(event->summary, "Turn failed");
        }
    } else if (strcmp(type, "turn.aborted") == 0 || strcmp(type, "turn_aborted") == 0) {
        event->kind = CODEX_EVENT_TURN_ABORTED;
        event->success = false;
        strcpy(event->summary, "Turn aborted");
    } else if (strcmp(type, "turn.failed") == 0 || strcmp(type, "error") == 0) {
        event->kind = CODEX_EVENT_TURN_FAILED;
        event->success = false;
        strcpy(event->summary, "Turn failed");
        value = cJSON_GetObjectItemCaseSensitive(root, "message");
        if (cJSON_IsString(value)) {
            event_adapter_ascii_copy(event->summary, sizeof(event->summary),
                                     value->valuestring);
        }
    } else if (contains_case_insensitive(type, "approval")) {
        event->kind = CODEX_EVENT_APPROVAL;
        strcpy(event->summary, "Approval required");
    } else if (strcmp(type, "item.started") == 0 ||
               strcmp(type, "item.updated") == 0 ||
               strcmp(type, "item.completed") == 0) {
        item = cJSON_GetObjectItemCaseSensitive(root, "item");
        value = item == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(item, "type");
        if (value == NULL && item != NULL) {
            value = cJSON_GetObjectItemCaseSensitive(item, "item_type");
        }
        if (cJSON_IsString(value) && strcmp(value->valuestring, "command_execution") == 0) {
            cJSON *command_value = cJSON_GetObjectItemCaseSensitive(item, "command");
            event->kind = CODEX_EVENT_COMMAND;
            if (cJSON_IsString(command_value)) {
                event_adapter_ascii_copy(event->summary, sizeof(event->summary),
                                         command_value->valuestring);
                event->is_test_command = event_adapter_is_test_command(command_value->valuestring);
            }
            value = cJSON_GetObjectItemCaseSensitive(item, "exit_code");
            if (cJSON_IsNumber(value)) {
                event->exit_code = value->valueint;
            }
        } else if (cJSON_IsString(value) && strcmp(value->valuestring, "file_change") == 0) {
            event->kind = CODEX_EVENT_FILE_CHANGED;
            cJSON *changes = cJSON_GetObjectItemCaseSensitive(item, "changes");
            cJSON *first = cJSON_IsArray(changes) ? cJSON_GetArrayItem(changes, 0) : NULL;
            cJSON *path = first == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(first, "path");
            if (cJSON_IsString(path)) {
                event_adapter_ascii_copy(event->path, sizeof(event->path), path->valuestring);
                snprintf(event->summary, sizeof(event->summary), "Changed %.*s",
                         (int)(sizeof(event->summary) - 9u), event->path);
            }
        }
    }
    cJSON_Delete(root);
    return event->kind != CODEX_EVENT_UNKNOWN;
}
#endif

int event_adapter_parse_line(const char *json_line, CodexEvent *out_event)
{
    if (json_line == NULL || out_event == NULL) {
        return 0;
    }
    event_clear(out_event);
#if CODEX_HAVE_CJSON
    if (parse_line_cjson(json_line, out_event)) {
        return 1;
    }
#endif
    event_clear(out_event);
    return parse_line_fallback(json_line, out_event);
}

const char *event_adapter_kind_name(enum CodexEventKind kind)
{
    switch (kind) {
    case CODEX_EVENT_TURN_STARTED: return "turn.started";
    case CODEX_EVENT_FILE_CHANGED: return "file_change";
    case CODEX_EVENT_COMMAND: return "command_execution";
    case CODEX_EVENT_APPROVAL: return "approval";
    case CODEX_EVENT_TURN_COMPLETED: return "turn.completed";
    case CODEX_EVENT_TURN_FAILED: return "turn.failed";
    case CODEX_EVENT_TURN_ABORTED: return "turn.aborted";
    default: return "unknown";
    }
}
