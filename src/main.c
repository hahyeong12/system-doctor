#include "collector.h"
#include "report.h"

#include <stdio.h>
#include <string.h>

static int refresh(Snapshot *snapshot)
{
    char error[256];

    snapshot_free(snapshot);
    puts("\nWindows 시스템 진단 중 (CPU 표본 수집에 몇 초가 걸립니다)");
    fflush(stdout);
    if (collect_windows(snapshot, error, sizeof(error)) < 0) {
        fprintf(stderr, "진단 실패: %s\n", error);
        return 0;
    }
    return 1;
}

static void show(const Snapshot *snapshot, char choice)
{
    report_time(snapshot);
    if (choice == '1')
        report_summary(snapshot);
    if (choice == '2') {
        report_memory(snapshot);
        report_processes(snapshot);
    }
    if (choice == '3')
        report_cpu(snapshot);
    if (choice == '1' || choice == '4')
        report_advice(snapshot);
}

int main(int argc, char *argv[])
{
    Snapshot snapshot = {0};
    if (argc == 2 && strcmp(argv[1], "--once") == 0) {
        int status = 1;
        if (refresh(&snapshot)) {
            show(&snapshot, '1');
            report_memory(&snapshot);
            report_processes(&snapshot);
            report_cpu(&snapshot);
            if (snapshot.memory_ok && snapshot.processes_ok &&
                snapshot.cpu_count == CPU_SAMPLE_COUNT)
                status = 0;
        }
        snapshot_free(&snapshot);
        return status;
    }
    if (argc != 1) {
        fprintf(stderr, "사용법: %s [--once]\n", argv[0]);
        return 2;
    }

    char input[64];
    int have_snapshot = 0;
    for (;;) {
        fputs("\n1. PC 전체 상태 진단\n2. 메모리 사용량 분석\n3. CPU 사용량 분석\n"
              "4. 문제 원인 및 개선 권장 사항\n5. 재진단\n6. 종료\n선택: ", stdout);
        fflush(stdout);
        if (!fgets(input, sizeof(input), stdin))
            break;
        if (strchr(input, '\n') == NULL && !feof(stdin)) {
            int c;
            do {
                c = getchar();
            } while (c != '\n' && c != EOF);
            puts("1부터 6 사이의 번호를 입력하세요.");
            continue;
        }
        input[strcspn(input, "\r\n")] = '\0';
        char choice = input[0];
        if (choice == '\0' || input[1] != '\0' || choice < '0' || choice > '6') {
            puts("1부터 6 사이의 번호를 입력하세요.");
            continue;
        }
        if (choice == '0' || choice == '6')
            break;
        if (!have_snapshot || choice == '1' || choice == '5')
            have_snapshot = refresh(&snapshot);
        if (have_snapshot)
            show(&snapshot, choice == '5' ? '1' : choice);
    }
    snapshot_free(&snapshot);
    return ferror(stdin) ? 1 : 0;
}
