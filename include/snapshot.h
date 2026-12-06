#ifndef SD_SNAPSHOT_H
#define SD_SNAPSHOT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct {
    uint32_t pid;
    uint64_t working_set;
    char name[1024];
} ProcessInfo;

typedef struct {
    bool memory_ok;
    uint64_t total_kib;
    uint64_t available_kib;
    bool processes_ok;
    ProcessInfo *processes;
    size_t process_count;
    uint64_t skipped;
    uint64_t enumeration_errors;
    time_t collected_at;
} Snapshot;

int snapshot_parse(const char *raw, Snapshot *snapshot,
                   char *error, size_t error_size);
void snapshot_free(Snapshot *snapshot);
void snapshot_sort(Snapshot *snapshot);
double snapshot_usage(const Snapshot *snapshot);
#endif
