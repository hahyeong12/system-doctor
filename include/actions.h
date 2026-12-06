#ifndef SD_ACTIONS_H
#define SD_ACTIONS_H

#include "snapshot.h"

typedef enum {
    ACTION_STARTUP_SETTINGS,
    ACTION_TASK_MANAGER,
    ACTION_RECYCLE_FILE,
    ACTION_CLOSE_APP,
    ACTION_TEST_PROCESS
} WindowsAction;

/* The action selects a fixed command. No caller-supplied process ID is accepted. */
typedef enum { APP_DENIED, APP_REQUESTED, APP_EXITED } AppCloseResult;
bool app_is_candidate(const ProcessInfo *process);
AppCloseResult close_user_app(const ProcessInfo *process);
int close_app_probe(void);
int report_user_startup(void);
int windows_action(WindowsAction action, uint32_t *test_pid);

#endif
