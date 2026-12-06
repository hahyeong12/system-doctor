#ifndef SD_SNAPSHOT_H
#define SD_SNAPSHOT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define CPU_SAMPLE_COUNT 3
#define DRIVE_COUNT 26

typedef struct {
    uint64_t total_bytes;
    uint64_t free_bytes;
    uint32_t serial;
} DriveInfo;

typedef struct {
    uint32_t pid;
    uint64_t working_set;
    char name[1024];
    uint64_t started_ticks;
    bool cpu_ok;
    double cpu_percent;
} ProcessInfo;

typedef struct {
    DriveInfo drives[DRIVE_COUNT];
    double cpu_samples[CPU_SAMPLE_COUNT];
    size_t cpu_count;
    uint32_t logical_processors;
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
