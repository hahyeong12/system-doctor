#define _POSIX_C_SOURCE 200809L
#include "snapshot.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool number(const char *text, uint64_t *value)
{
    if (!*text) return false;
    for (const char *p = text; *p; ++p)
        if (*p < '0' || *p > '9') return false;
    errno = 0;
    char *end;
    unsigned long long n = strtoull(text, &end, 10);
    if (errno == ERANGE || *end || n > UINT64_MAX) return false;
    *value = (uint64_t)n;
    return true;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* UTF-8 bytes are hex on the wire. Sanitize terminal control characters. */
static bool decode_name(const char *hex, char *name, size_t size)
{
    size_t length = strlen(hex);
    if (!length || length % 2 || length / 2 >= size) return false;
    for (size_t i = 0; i < length / 2; ++i) {
        int hi = hex_digit(hex[2 * i]), lo = hex_digit(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        unsigned char c = (unsigned char)(hi * 16 + lo);
        name[i] = (c < 32 || c == 127) ? '?' : (char)c;
    }
    name[length / 2] = '\0';
    return true;
}

void snapshot_free(Snapshot *snapshot)
{
    free(snapshot->processes);
    memset(snapshot, 0, sizeof(*snapshot));
}

int snapshot_parse(const char *raw, Snapshot *snapshot,
                   char *error, size_t error_size)
{
    Snapshot parsed = {0};
    char *copy = strdup(raw);
    if (!copy) {
        snprintf(error, error_size, "파싱 메모리 할당 실패");
        return -1;
    }
    bool header = false, memory = false, processes = false, end = false;
    size_t capacity = 0, cpu_intervals = 0;
    bool logical = false;
    char *line = copy;
    while (*line) {
        char *next = strchr(line, '\n');
        if (next) *next++ = '\0';
        size_t length = strlen(line);
        if (length && line[length - 1] == '\r') line[--length] = '\0';
        if (end || !length) goto invalid;
        char *fields[7];
        size_t count = 1;
        fields[0] = line;
        for (char *p = line; *p; ++p) {
            if (*p == '|') {
                if (count == sizeof(fields) / sizeof(fields[0])) goto invalid;
                *p = '\0';
                fields[count++] = p + 1;
            }
        }
        if (!header) {
            if (count != 1 || strcmp(fields[0], "SD1")) goto invalid;
            header = true;
        } else if (!strcmp(fields[0], "MEM")) {
            if (memory) goto invalid;
            memory = true;
            if (count == 4 && !strcmp(fields[1], "OK")) {
                if (!number(fields[2], &parsed.total_kib) ||
                    !number(fields[3], &parsed.available_kib) ||
                    !parsed.total_kib || parsed.available_kib > parsed.total_kib)
                    goto invalid;
                parsed.memory_ok = true;
            } else if (count != 2 || strcmp(fields[1], "ERROR")) goto invalid;
        } else if (!strcmp(fields[0], "DISK")) {
            uint64_t total, available, serial;
            if (count != 5 || strlen(fields[1]) != 1 ||
                fields[1][0] < 'A' || fields[1][0] > 'Z' ||
                !number(fields[2], &total) || !number(fields[3], &available) ||
                !number(fields[4], &serial) || serial > UINT32_MAX ||
                !total || available > total) goto invalid;
            DriveInfo *drive = &parsed.drives[fields[1][0] - 'A'];
            if (drive->total_bytes) goto invalid;
            *drive = (DriveInfo){total, available, (uint32_t)serial};
        } else if (!strcmp(fields[0], "CPU")) {
            uint64_t idle, elapsed;
            if (++cpu_intervals > CPU_SAMPLE_COUNT) goto invalid;
            if (count == 2 && !strcmp(fields[1], "ERROR")) {
                /* The failed interval contributes no zero-valued sample. */
            } else if (count == 3 && number(fields[1], &idle) &&
                       number(fields[2], &elapsed) && elapsed && idle <= elapsed) {
                parsed.cpu_samples[parsed.cpu_count++] =
                    100.0 * (double)(elapsed - idle) / (double)elapsed;
            } else goto invalid;
        } else if (!strcmp(fields[0], "LOGICAL")) {
            uint64_t cores;
            if (logical || parsed.process_count || count != 2 ||
                !number(fields[1], &cores) || cores > UINT32_MAX) goto invalid;
            logical = true;
            parsed.logical_processors = (uint32_t)cores;
        } else if (!strcmp(fields[0], "PROC")) {
            uint64_t pid, bytes;
            if (processes || (count != 4 && count != 6 && count != 7) ||
                !number(fields[1], &pid) || pid > UINT32_MAX ||
                !number(fields[2], &bytes)) goto invalid;
            if (parsed.process_count == capacity) {
                if (capacity >= 65536) goto invalid;
                size_t new_capacity = capacity ? capacity * 2 : 128;
                ProcessInfo *items = realloc(parsed.processes,
                                             new_capacity * sizeof(*items));
                if (!items) goto invalid;
                parsed.processes = items;
                capacity = new_capacity;
            }
            ProcessInfo *item = &parsed.processes[parsed.process_count];
            if (!decode_name(fields[3], item->name, sizeof(item->name))) goto invalid;
            item->pid = (uint32_t)pid;
            item->working_set = bytes;
            item->cpu_ok = false;
            item->cpu_percent = 0.0;
            item->started_ticks = 0;
            if (count == 7 && !number(fields[6], &item->started_ticks)) goto invalid;
            if (count >= 6) {
                uint64_t delta, elapsed;
                if (!number(fields[4], &delta) || !number(fields[5], &elapsed))
                    goto invalid;
                if (elapsed && parsed.logical_processors) {
                    double capacity_ticks = (double)elapsed * parsed.logical_processors;
                    if ((double)delta <= capacity_ticks) {
                        item->cpu_percent = 100.0 * (double)delta / capacity_ticks;
                        item->cpu_ok = true;
                    }
                }
            }
            ++parsed.process_count;
        } else if (!strcmp(fields[0], "PROCS")) {
            if (processes) goto invalid;
            processes = true;
            if (count == 4 && !strcmp(fields[1], "OK")) {
                if (!number(fields[2], &parsed.skipped) ||
                    !number(fields[3], &parsed.enumeration_errors)) goto invalid;
                parsed.processes_ok = parsed.process_count > 0;
            } else if (count == 2 && !strcmp(fields[1], "ERROR")) {
                parsed.processes_ok = false;
            } else goto invalid;
        } else if (count == 1 && !strcmp(fields[0], "END")) {
            if (!memory || !processes) goto invalid;
            end = true;
        } else goto invalid;
        if (!next) break;
        line = next;
    }
    if (!header || !memory || !processes || !end) goto invalid;
    parsed.collected_at = time(NULL);
    if (!parsed.processes_ok) {
        free(parsed.processes);
        parsed.processes = NULL;
        parsed.process_count = 0;
    }
    free(copy);
    *snapshot = parsed;
    return 0;
invalid:
    snprintf(error, error_size, "빈 출력, 손상되거나 불완전한 PowerShell 데이터");
    free(copy);
    snapshot_free(&parsed);
    return -1;
}

static int compare_processes(const void *left, const void *right)
{
    const ProcessInfo *a = left, *b = right;
    if (a->working_set != b->working_set)
        return a->working_set < b->working_set ? 1 : -1;
    return (a->pid > b->pid) - (a->pid < b->pid);
}

void snapshot_sort(Snapshot *snapshot)
{
    if (snapshot->process_count > 1)
        qsort(snapshot->processes, snapshot->process_count,
              sizeof(*snapshot->processes), compare_processes);
}

double snapshot_usage(const Snapshot *snapshot)
{
    if (!snapshot->memory_ok || !snapshot->total_kib) return 0.0;
    return (double)(snapshot->total_kib - snapshot->available_kib) /
           (double)snapshot->total_kib * 100.0;
}
