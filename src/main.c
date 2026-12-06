#include "collector.h"
#include "report.h"

#include <stdio.h>
#include <string.h>

static int diagnose(void)
{
    Snapshot snapshot = {0};
    char error[256];
    int status = 1;

    puts("\nWindows 시스템 진단");
    fflush(stdout);
    if (collect_windows(&snapshot, error, sizeof(error)) < 0) {
        fprintf(stderr, "진단 실패: %s\n", error);
    } else {
        report_time(&snapshot);
        report_memory(&snapshot);
        report_processes(&snapshot);
        report_advice(&snapshot);
        status = snapshot.memory_ok && snapshot.processes_ok ? 0 : 1;
    }
    snapshot_free(&snapshot);
    return status;
}

int main(int argc, char *argv[])
{
    if (argc == 2 && strcmp(argv[1], "--once") == 0)
        return diagnose();
    if (argc != 1) {
        fprintf(stderr, "사용법: %s [--once]\n", argv[0]);
        return 2;
    }

    char input[64];
    for (;;) {
        fputs("\n1. Windows 진단 / 재진단\n0. 종료\n선택: ", stdout);
        fflush(stdout);
        if (!fgets(input, sizeof(input), stdin))
            return ferror(stdin) ? 1 : 0;
        if (strchr(input, '\n') == NULL && !feof(stdin)) {
            int c;
            do {
                c = getchar();
            } while (c != '\n' && c != EOF);
            puts("1 또는 0을 입력하세요.");
            continue;
        }
        input[strcspn(input, "\r\n")] = '\0';
        if (strcmp(input, "0") == 0)
            return 0;
        if (strcmp(input, "1") == 0)
            diagnose();
        else
            puts("1 또는 0을 입력하세요.");
    }
}
