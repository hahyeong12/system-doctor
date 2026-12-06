#ifndef SD_ACTIONS_H
#define SD_ACTIONS_H

#include <stdint.h>

typedef enum {
    ACTION_STARTUP_SETTINGS,
    ACTION_TASK_MANAGER,
    ACTION_RECYCLE_FILE,
    ACTION_TEST_PROCESS
} WindowsAction;

/* The action selects a fixed command. No caller-supplied process ID is accepted. */
int windows_action(WindowsAction action, uint32_t *test_pid);

#endif
