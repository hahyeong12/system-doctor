#include "runner.h"
#include "snapshot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

int main(void)
{
    char error[256];
    Snapshot snapshot = {0};
    const char valid[] =
        "SD1\r\nMEM|OK|8192|2048\r\n"
        "PROC|7|100|41\r\nPROC|42|200|ED959CEAB880\r\n"
        "PROC|3|200|421B\r\nPROCS|OK|1|2\r\nEND\r\n";

    CHECK(snapshot_parse(valid, &snapshot, error, sizeof(error)) == 0);
    CHECK(snapshot.memory_ok && snapshot.processes_ok);
    CHECK(snapshot_usage(&snapshot) == 75.0);
    CHECK(snapshot.process_count == 3 && snapshot.skipped == 1 &&
          snapshot.enumeration_errors == 2);
    snapshot_sort(&snapshot);
    CHECK(snapshot.processes[0].pid == 3 && snapshot.processes[1].pid == 42 &&
          snapshot.processes[2].pid == 7);
    CHECK(strcmp(snapshot.processes[0].name, "B?") == 0);
    CHECK(strcmp(snapshot.processes[1].name, "한글") == 0);
    snapshot_free(&snapshot);

    CHECK(snapshot_parse("SD1\nMEM|ERROR\nPROCS|ERROR\nEND\n",
                         &snapshot, error, sizeof(error)) == 0);
    CHECK(!snapshot.memory_ok && !snapshot.processes_ok);
    snapshot_free(&snapshot);
    CHECK(snapshot_parse("SD1\nMEM|OK|3|4\nPROCS|ERROR\nEND\n",
                         &snapshot, error, sizeof(error)) < 0);
    CHECK(snapshot_parse("SD1\nMEM|ERROR\nPROCS|ERROR\n",
                         &snapshot, error, sizeof(error)) < 0);

    CommandResult result;
    char *command[] = {"sh", "-c", "read line && exit 9; printf out; printf err >&2; exit 7", NULL};
    CHECK(command_run(command, &result, error, sizeof(error)) == 0);
    CHECK(!result.signaled && result.exit_code == 7);
    CHECK(strcmp(result.out, "out") == 0 && strcmp(result.err, "err") == 0);
    command_result_free(&result);

    char *large[] = {"sh", "-c",
                     "awk 'BEGIN {for (i=0; i<65536; i++) print 1}'; printf done >&2", NULL};
    CHECK(command_run(large, &result, error, sizeof(error)) == 0);
    CHECK(result.exit_code == 0 && strlen(result.out) == 131072 &&
          strcmp(result.err, "done") == 0);
    command_result_free(&result);

    char *missing[] = {"/nonexistent/system-doctor-command", NULL};
    CHECK(command_run(missing, &result, error, sizeof(error)) == 0);
    CHECK(result.exit_code == 127 && strstr(result.err, "execvp") != NULL);
    command_result_free(&result);
    puts("핵심 테스트 통과");
    return 0;
}
