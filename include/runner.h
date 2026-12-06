#ifndef SD_RUNNER_H
#define SD_RUNNER_H
#include <stddef.h>

typedef struct {
    char *out;
    char *err;
    int exit_code;
    int signaled;
} CommandResult;

/* Captures both streams concurrently; no shell is involved. */
int command_run(char *const argv[], CommandResult *result,
                char *error, size_t error_size);
void command_result_free(CommandResult *result);
#endif
