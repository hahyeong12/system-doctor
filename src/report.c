#define _POSIX_C_SOURCE 200809L
#include "report.h"

#include <inttypes.h>
#include <stdio.h>

void report_time(const Snapshot *snapshot)
{
    struct tm local;
    char formatted[64];

    if (localtime_r(&snapshot->collected_at, &local) &&
        strftime(formatted, sizeof(formatted), "%Y-%m-%d %H:%M:%S %Z", &local))
        printf("수집 시각: %s\n", formatted);
}

void report_memory(const Snapshot *snapshot)
{
    puts("\nWindows 물리 RAM");
    if (!snapshot->memory_ok) {
        puts("Windows RAM 정보를 가져오지 못했습니다.");
        return;
    }

    const double kib_per_gib = 1024.0 * 1024.0;
    printf("전체(Windows에서 사용 가능한 물리 용량): %.2f GiB\n",
           snapshot->total_kib / kib_per_gib);
    printf("현재 사용 가능: %.2f GiB\n", snapshot->available_kib / kib_per_gib);
    printf("사용 중 추정: %.2f GiB (%.1f%%)\n",
           (snapshot->total_kib - snapshot->available_kib) / kib_per_gib,
           snapshot_usage(snapshot));
}

void report_processes(const Snapshot *snapshot)
{
    puts("\nWindows 메모리 사용량 상위 10개 프로세스");
    if (!snapshot->processes_ok) {
        puts("Windows 프로세스 정보를 가져오지 못했습니다.");
        return;
    }

    puts("       PID    작업 집합(MiB)  프로세스 이름");
    for (size_t i = 0; i < snapshot->process_count && i < 10; ++i) {
        const ProcessInfo *process = &snapshot->processes[i];
        printf("%10" PRIu32 " %16.2f  %s\n", process->pid,
               process->working_set / (1024.0 * 1024.0), process->name);
    }
    if (snapshot->skipped || snapshot->enumeration_errors)
        printf("일부 누락 가능 (조회 중 제외 %" PRIu64 "개, 열거 오류 %" PRIu64 "건)\n",
               snapshot->skipped, snapshot->enumeration_errors);
    puts("작업 집합은 RAM에 올라온 페이지이며, 공유 페이지가 여러 프로세스에 포함될 수 있습니다.");
}

void report_advice(const Snapshot *snapshot)
{
    puts("\n메모리 상태 및 권장 사항");
    if (!snapshot->memory_ok) {
        puts("현재 메모리 압박 가능성을 판단할 수 없습니다. 잠시 후 다시 진단해 보세요.");
        return;
    }

    if (snapshot_usage(snapshot) >= 90.0 || snapshot->available_kib < 1024U * 1024U) {
        puts("메모리 압박 가능성이 있습니다 (사용률 90% 이상 또는 사용 가능 RAM 1 GiB 미만).");
        puts("작업을 저장하고, 사용자가 필요 없다고 확인한 앱이나 브라우저 탭을 정상적으로 닫아 보세요.");
        puts("느려짐이 계속되면 Windows 작업 관리자에서 메모리 상태를 확인하고 다시 진단하세요.");
    } else {
        puts("이번 측정값은 메모리 압박 가능성의 기준에 해당하지 않습니다.");
        puts("느려짐이 느껴질 때 다시 진단해 사용 가능 RAM의 변화를 확인해 보세요.");
    }
}
