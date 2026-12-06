#ifndef SD_COLLECTOR_H
#define SD_COLLECTOR_H
#include "snapshot.h"
int collect_windows(Snapshot *snapshot, char *error, size_t error_size);
int collect_disks(DriveInfo drives[DRIVE_COUNT], time_t *collected_at);
#endif
