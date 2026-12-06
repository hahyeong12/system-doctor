#ifndef SD_REPORT_H
#define SD_REPORT_H
#include "snapshot.h"
void report_time(const Snapshot *snapshot);
void report_summary(const Snapshot *snapshot);
void report_storage(const DriveInfo drives[DRIVE_COUNT]);
void report_memory(const Snapshot *snapshot);
void report_cpu(const Snapshot *snapshot);
void report_processes(const Snapshot *snapshot);
void report_advice(const Snapshot *snapshot);
#endif
