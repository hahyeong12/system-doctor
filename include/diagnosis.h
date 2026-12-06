#ifndef SD_DIAGNOSIS_H
#define SD_DIAGNOSIS_H

#include "snapshot.h"

#define RAM_HIGH_PERCENT 90.0
#define RAM_LOW_AVAILABLE_KIB (1024U * 1024U)
#define RAM_INTEREST_PERCENT 70.0
#define RAM_INTEREST_AVAILABLE_KIB (5U * 1024U * 1024U / 2U)
#define RAM_INTEREST_LABEL "메모리 여유 제한적 · 관심"
#define CPU_HIGH_PERCENT 85.0
#define PROCESS_LIMIT 10
#define DISK_LOW_PERCENT 10.0
#define DISK_LOW_BYTES (5ULL * 1024 * 1024 * 1024)

typedef enum {
    LOAD_UNKNOWN,
    LOAD_NORMAL,
    LOAD_LIMITED,
    LOAD_HIGH_SOME,
    LOAD_HIGH_ALL
} LoadState;

LoadState diagnose_drive(const DriveInfo *drive);
LoadState diagnose_memory(const Snapshot *snapshot);
LoadState diagnose_cpu(const Snapshot *snapshot);
const char *process_description(const char *name);
const char *process_caution(const char *name);
const char *process_category(const ProcessInfo *process);
bool app_is_candidate(const ProcessInfo *process);
size_t top_cpu_processes(const Snapshot *snapshot,
                         const ProcessInfo *ranked[PROCESS_LIMIT]);

#endif
