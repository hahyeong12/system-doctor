#ifndef SD_REPORT_FILE_H
#define SD_REPORT_FILE_H

#include "comparison.h"

/* On success, filename contains the new path. On failure, errno describes it. */
int save_report(const Measurement *current, const Comparison *comparison,
                char *filename, size_t filename_size);

#endif
