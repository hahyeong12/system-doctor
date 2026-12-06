#define _POSIX_C_SOURCE 200809L
#include "storage.h"
#include "runner.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char storage_script[] = {
#include "storage_script.h"
    0
};

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static int decode(const char *encoded, char *out, size_t capacity)
{
    size_t length = strlen(encoded);
    if (!length || length % 2 || length / 2 >= capacity)
        return 0;
    for (size_t i = 0; i < length; i += 2) {
        int high = hex_value(encoded[i]), low = hex_value(encoded[i + 1]);
        if (high < 0 || low < 0 || high * 16 + low < 32 || high * 16 + low == 127)
            return 0;
        out[i / 2] = (char)(high * 16 + low);
    }
    out[length / 2] = '\0';
    return 1;
}

static int number(const char *text, uint64_t *out)
{
    if (!*text || strspn(text, "0123456789") != strlen(text))
        return 0;
    errno = 0;
    uintmax_t value = strtoumax(text, NULL, 10);
    if (errno || value > UINT64_MAX)
        return 0;
    *out = (uint64_t)value;
    return 1;
}

static int parse_scan(char *raw, FileScan *scan)
{
    char *state;
    char *line = strtok_r(raw, "\r\n", &state);
    uint64_t seen, skipped, bounded;
    FileScan parsed = {0};

    if (!line)
        return -1;
    char *record = line;
    char *fields[5];
    for (size_t i = 0; i < 4; ++i) {
        fields[i] = record;
        record = strchr(record, '|');
        if (!record)
            return -1;
        *record++ = '\0';
    }
    if (strcmp(fields[0], "FILES") ||
        !decode(fields[1], parsed.root, sizeof(parsed.root)) ||
        !number(fields[2], &seen) || seen > 1500 ||
        !number(fields[3], &skipped) || skipped > seen ||
        !number(record, &bounded) || bounded > 1)
        return -1;
    strcpy(parsed.root_encoded, fields[1]);
    parsed.seen = (unsigned)seen;
    parsed.skipped = (unsigned)skipped;
    parsed.bounded = (unsigned)bounded;

    while ((line = strtok_r(NULL, "\r\n", &state))) {
        if (!strcmp(line, "FILES|END")) {
            if (strtok_r(NULL, "\r\n", &state))
                return -1;
            *scan = parsed;
            return 0;
        }
        if (parsed.count == FILE_CANDIDATES)
            return -1;
        record = line;
        for (size_t i = 0; i < 4; ++i) {
            fields[i] = record;
            record = strchr(record, '|');
            if (!record)
                return -1;
            *record++ = '\0';
        }
        FileCandidate *item = &parsed.items[parsed.count];
        if (strcmp(fields[0], "FILE") ||
            !decode(fields[1], item->name, sizeof(item->name)) ||
            !number(fields[2], &item->bytes) || strlen(fields[3]) != 19 ||
            strspn(fields[3], "0123456789- :") != 19 ||
            strlen(record) != sizeof(item->stamp) - 1 ||
            strspn(record, "0123456789ABCDEF") != sizeof(item->stamp) - 1 ||
            (parsed.count && item->bytes > parsed.items[parsed.count - 1].bytes))
            return -1;
        strcpy(item->encoded, fields[1]);
        strcpy(item->modified, fields[3]);
        strcpy(item->stamp, record);
        ++parsed.count;
    }
    return -1;
}

static int run_storage(const char *data, CommandResult *result)
{
    char error[256];
    if (powershell_run_input(storage_script, data, result, error, sizeof(error)) < 0)
        return -1;
    if (result->signaled || result->exit_code) {
        command_result_free(result);
        return -1;
    }
    return 0;
}

int scan_downloads(FileScan *scan)
{
    CommandResult result;
    if (run_storage("SCAN\n", &result) < 0)
        return -1;
    int status = parse_scan(result.out, scan);
    command_result_free(&result);
    return status;
}

static int has_reply(const char *input, const char *reply)
{
    CommandResult result;
    if (run_storage(input, &result) < 0)
        return -1;
    size_t length = strlen(reply);
    int ok = !strncmp(result.out, reply, length) &&
             (!strcmp(result.out + length, "\r\n") || !strcmp(result.out + length, "\n"));
    command_result_free(&result);
    return ok ? 0 : -1;
}

int recycle_candidate(const FileScan *scan, size_t index)
{
    if (index >= scan->count)
        return -1;
    const FileCandidate *item = &scan->items[index];
    char data[2 * FILE_ENCODED_SIZE + sizeof(item->stamp) + 16];
    snprintf(data, sizeof(data), "RECYCLE\n%s\n%s\n%s\n", item->encoded, item->stamp,
             scan->root_encoded);
    return has_reply(data, "FILES|RECYCLED");
}

int recycle_probe(void)
{
    return has_reply("PROBE\n", "FILES|PROBE-OK");
}

static void skip_spaces(const char **input)
{
    while (isspace((unsigned char)**input))
        ++*input;
}

static bool read_index(const char **input, size_t limit, size_t *index)
{
    skip_spaces(input);
    if (**input < '0' || **input > '9')
        return false;
    size_t value = 0;
    while (**input >= '0' && **input <= '9') {
        value = value * 10 + (size_t)(**input - '0');
        if (value > limit)
            return false;
        ++*input;
    }
    skip_spaces(input);
    *index = value;
    return value != 0;
}

SelectionResult select_files(const char *input, const FileScan *scan, FileSelection *selection)
{
    FileSelection parsed = {0};
    *selection = parsed;
    skip_spaces(&input);
    if (!*input)
        return FILE_SELECTION_EMPTY;

    for (;;) {
        size_t first, last;
        if (!read_index(&input, scan->count, &first))
            return FILE_SELECTION_INVALID;
        last = first;
        if (*input == '-') {
            ++input;
            if (!read_index(&input, scan->count, &last) || last < first)
                return FILE_SELECTION_INVALID;
        }
        for (size_t i = first - 1; i < last; ++i) {
            if (parsed.included[i])
                continue;
            if (UINT64_MAX - parsed.bytes < scan->items[i].bytes)
                return FILE_SELECTION_INVALID;
            parsed.included[i] = true;
            ++parsed.count;
            parsed.bytes += scan->items[i].bytes;
        }
        if (!*input) {
            *selection = parsed;
            return FILE_SELECTION_OK;
        }
        if (*input++ != ',')
            return FILE_SELECTION_INVALID;
    }
}

static const char *file_caution(const FileCandidate *item)
{
    const char *extension = strrchr(item->name, '.');
    if (extension && !strcasecmp(extension, ".pdf"))
        return "PDF · 과제나 개인 문서일 수 있습니다. 내용과 필요 여부를 먼저 확인하세요.";
    if (!strncmp(item->name, "SystemDoctor-dummy-", sizeof("SystemDoctor-dummy-") - 1))
        return "시연용 이름의 미디어 · 직접 만든 테스트 파일인지 확인하세요.";
    return "미디어 · 보관이 필요한지 확인하세요.";
}

void print_candidates(const FileScan *scan)
{
    printf("\n다운로드 폴더 · 검사 %u개 · 접근 제한 또는 제외 %u개%s\n",
           scan->seen, scan->skipped, scan->bounded ? " · 검사 한도 도달" : "");
    puts("범위: 로컬 다운로드 폴더의 미디어와 PDF");
    puts("보호된 위치, 숨김·시스템 파일과 연결 항목은 제외합니다.");
    if (!scan->count) {
        puts("이 범위의 정리 후보가 없습니다.");
        return;
    }
    for (size_t i = 0; i < scan->count; ++i) {
        const FileCandidate *item = &scan->items[i];
        printf("  %2zu. %s\n      %.2f MiB · 수정 %s UTC\n      %s\n", i + 1, item->name,
               item->bytes / 1048576.0, item->modified, file_caution(item));
    }
    puts("사용자 확인 후 휴지통 이동을 검토할 수 있습니다.");
    puts("수정 시각은 마지막 사용 시각이 아닙니다.");
}

void print_selected_files(const FileScan *scan, const FileSelection *selection)
{
    printf("\n선택한 파일 %zu개 · 합계 %" PRIu64 "바이트 (%.2f MiB)\n",
           selection->count, selection->bytes, selection->bytes / 1048576.0);
    for (size_t i = 0; i < scan->count; ++i) {
        if (!selection->included[i])
            continue;
        const FileCandidate *item = &scan->items[i];
        printf("  %zu. %s\n  크기 %" PRIu64 "바이트\n  경로 %s\\%s\n  수정 %s UTC\n  %s\n",
               i + 1, item->name, item->bytes, scan->root, item->name, item->modified,
               file_caution(item));
    }
    puts("휴지통으로 이동해도 디스크 여유 공간이 즉시 늘지 않을 수 있습니다.");
}
