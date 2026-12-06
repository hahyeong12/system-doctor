#define _POSIX_C_SOURCE 200809L
#include "storage.h"
#include "runner.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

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
            strspn(fields[3], "0123456789- :") != 19 || strlen(record) != 72 ||
            strspn(record, "0123456789ABCDEF") != 72 ||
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

void print_candidates(const FileScan *scan)
{
    printf("\n다운로드 폴더 · 검사 %u개 · 접근 제한 또는 제외 %u개%s\n",
           scan->seen, scan->skipped, scan->bounded ? " · 검사 한도 도달" : "");
    if (!scan->count) {
        puts("이 범위의 정리 후보가 없습니다.");
        return;
    }
    for (size_t i = 0; i < scan->count; ++i) {
        const FileCandidate *item = &scan->items[i];
        const char *extension = strrchr(item->name, '.');
        printf("  %2zu. %s\n      %.2f MiB · %s UTC · %s\n", i + 1, item->name,
               item->bytes / 1048576.0, item->modified, extension ? extension : "-");
    }
    puts("파일이 필요한지는 직접 확인하세요. 오래된 수정일은 미사용의 증거가 아닙니다.");
}
