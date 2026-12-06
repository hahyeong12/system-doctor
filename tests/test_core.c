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

    const char cpu[] =
        "SD1\nMEM|ERROR\nLOGICAL|4\n"
        "CPU|250|1000\nCPU|ERROR\nCPU|1000|1000\n"
        "PROC|1|1|41|1000|1000\nPROC|2|1|42|0|0\n"
        "PROC|3|1|43|0|1000\nPROC|4|1|44|4001|1000\n"
        "PROCS|OK|0|0\nEND\n";
    CHECK(snapshot_parse(cpu, &snapshot, error, sizeof(error)) == 0);
    CHECK(snapshot.cpu_count == 2 && snapshot.logical_processors == 4);
    CHECK(snapshot.cpu_samples[0] == 75.0 && snapshot.cpu_samples[1] == 0.0);
    CHECK(snapshot.processes[0].cpu_ok && snapshot.processes[0].cpu_percent == 25.0);
    CHECK(!snapshot.processes[1].cpu_ok);
    CHECK(snapshot.processes[2].cpu_ok && snapshot.processes[2].cpu_percent == 0.0);
    CHECK(!snapshot.processes[3].cpu_ok);
    snapshot_free(&snapshot);

    CHECK(snapshot_parse("SD1\nMEM|ERROR\nCPU|1|0\nPROCS|ERROR\nEND\n",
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
