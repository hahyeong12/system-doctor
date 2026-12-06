#ifndef SD_COMPARISON_H
#define SD_COMPARISON_H

#include "actions.h"
#include "diagnosis.h"

#define COMPARISON_BUFFER_SIZE 6500

typedef struct {
    DriveInfo drives[DRIVE_COUNT];
    time_t collected_at;
    uint64_t total_kib;
    uint64_t available_kib;
    bool memory_ok;
    size_t cpu_count;
    double cpu_percent;
    LoadState memory_state;
    LoadState cpu_state;
} Measurement;

typedef struct {
    size_t succeeded;
    size_t failed;
    uint64_t selected_bytes;
    uint64_t recycled_bytes;
} RecycleSummary;

typedef struct {
    Measurement before;
    bool baseline_set;
    bool after_attempted;
    bool action_attempted;
    WindowsAction action;
    bool action_success;
    bool action_pending;
    RecycleSummary recycle;
} Comparison;

Measurement measurement_from(const Snapshot *snapshot);
const char *measurement_time(time_t collected_at, char buffer[64]);
int format_comparison(char *text, size_t size, const Comparison *comparison,
                      const Measurement *after);

#endif
