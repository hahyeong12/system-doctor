#define _POSIX_C_SOURCE 200809L
#include "report.h"
#include "diagnosis.h"

#include <inttypes.h>
#include <langinfo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/ioctl.h>

static void gauge(double value, double scale, unsigned width)
{
    const char *term = getenv("TERM");
    bool terminal = isatty(STDOUT_FILENO) && term && strcmp(term, "dumb") &&
                    !getenv("NO_COLOR") && !strcasecmp(nl_langinfo(CODESET), "UTF-8");
    unsigned full = scale > 0 ? (unsigned)(value * width / scale + 0.5) : 0;
    if (full > width)
        full = width;
    putchar('[');
    if (terminal)
        fputs("\033[36m", stdout);
    for (unsigned i = 0; i < width; ++i)
        fputs(terminal ? (i < full ? "█" : "░") : (i < full ? "#" : "-"), stdout);
    if (terminal)
        fputs("\033[0m", stdout);
    putchar(']');
}

void report_time(const Snapshot *snapshot)
{
    struct tm local;
    char formatted[64];

    if (localtime_r(&snapshot->collected_at, &local) &&
        strftime(formatted, sizeof(formatted), "%Y-%m-%d %H:%M:%S %Z", &local))
        printf("수집 시각: %s\n", formatted);
}

void report_summary(const Snapshot *snapshot)
{
    LoadState ram = diagnose_memory(snapshot);
    LoadState cpu = diagnose_cpu(snapshot);
    bool disk_low = false, disk_known = false;
    for (size_t i = 0; i < DRIVE_COUNT; ++i) {
        disk_low |= diagnose_drive(&snapshot->drives[i]) == LOAD_HIGH_ALL;
        disk_known |= snapshot->drives[i].total_bytes != 0;
    }
    bool attention = ram == LOAD_HIGH_ALL || cpu == LOAD_HIGH_ALL || cpu == LOAD_HIGH_SOME || disk_low;
    bool missing = ram == LOAD_UNKNOWN || cpu == LOAD_UNKNOWN || !disk_known;
    if (attention)
        puts("\n상태: 주의 · 자원 사용량을 확인하세요.");
    else if (missing)
        puts("\n상태: 확인 필요 · 일부 측정값이 없습니다.");
    else if (ram == LOAD_LIMITED)
        puts("\n상태: " RAM_INTEREST_LABEL);
    else
        puts("\n상태: 정상 · 이번 측정에서 문제 징후가 없습니다.");
    if (snapshot->cpu_count == CPU_SAMPLE_COUNT) {
        double total = 0;
        for (size_t i = 0; i < snapshot->cpu_count; ++i)
            total += snapshot->cpu_samples[i];
        printf("  CPU  평균 %.1f%% (약 1초 간격으로 %d구간 측정)\n",
               total / CPU_SAMPLE_COUNT, CPU_SAMPLE_COUNT);
    } else {
        printf("  CPU  전체 평균 측정 불가 (유효 구간 %zu/%d)\n",
               snapshot->cpu_count, CPU_SAMPLE_COUNT);
    }
    if (snapshot->memory_ok) {
        printf("  RAM  %.1f%% 사용 중 · %.2f GiB 사용 가능\n",
               snapshot_usage(snapshot), snapshot->available_kib / 1048576.0);
        if (ram == LOAD_LIMITED && (attention || missing))
            puts("       " RAM_INTEREST_LABEL);
    } else {
        puts("  RAM  측정 불가");
    }
}

void report_storage(const DriveInfo drives[DRIVE_COUNT])
{
    const double gib = 1073741824.0;
    bool found = false;
    puts("\nWindows 로컬 드라이브");
    for (size_t i = 0; i < DRIVE_COUNT; ++i) {
        const DriveInfo *drive = &drives[i];
        LoadState state = diagnose_drive(drive);
        if (state == LOAD_UNKNOWN)
            continue;
        found = true;
        double used = 100.0 * (drive->total_bytes - drive->free_bytes) / drive->total_bytes;
        printf("  %c: %.1f%% 사용 · %s\n", (int)('A' + i), used,
               state == LOAD_HIGH_ALL ? "주의 · 남은 용량 확인" : "정상 범위");
        printf("     전체 %.2f GiB\n     사용 %.2f GiB · 남음 %.2f GiB\n", drive->total_bytes / gib,
               (drive->total_bytes - drive->free_bytes) / gib, drive->free_bytes / gib);
    }
    if (!found)
        puts("  저장공간 측정 불가");
}

void report_memory(const Snapshot *snapshot)
{
    puts("\nWindows 물리 RAM");
    if (!snapshot->memory_ok) {
        puts("Windows RAM 정보를 가져오지 못했습니다.");
        return;
    }

    fputs("RAM ", stdout);
    gauge(snapshot_usage(snapshot), 100, 12);
    LoadState memory = diagnose_memory(snapshot);
    printf(" %.1f%% · %s\n", snapshot_usage(snapshot),
           memory == LOAD_HIGH_ALL ? "사용 가능량 확인" :
           memory == LOAD_LIMITED ? RAM_INTEREST_LABEL : "정상 범위");
    const double kib_per_gib = 1024.0 * 1024.0;
    printf("전체(Windows에서 사용 가능한 물리 용량): %.2f GiB\n",
           snapshot->total_kib / kib_per_gib);
    printf("현재 사용 가능: %.2f GiB\n", snapshot->available_kib / kib_per_gib);
    printf("사용 중 추정: %.2f GiB (%.1f%%)\n",
           (snapshot->total_kib - snapshot->available_kib) / kib_per_gib,
           snapshot_usage(snapshot));
}

static bool narrow_view(void)
{
    struct winsize size;
    return ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col && size.ws_col <= 56;
}

static void report_process(const ProcessInfo *process, double value, double scale)
{
    printf("%10" PRIu32 " %12.2f  ", process->pid,
           process->working_set / (1024.0 * 1024.0));
    if (process->cpu_ok)
        printf("%6.2f%%  ", process->cpu_percent);
    else
        printf("%7s  ", "-");
    if (narrow_view())
        printf("\n  %s\n  %s\n", process->name, process_description(process->name));
    else
        printf("%s (%s)\n", process->name, process_description(process->name));
    fputs("  ", stdout);
    gauge(value, scale, 8);
    printf(narrow_view() ? "\n  %s\n" : "  %s\n", process_category(process));
}

void report_processes(const Snapshot *snapshot)
{
    printf("\nWindows 메모리 사용량 상위 %d개 프로세스\n", PROCESS_LIMIT);
    if (!snapshot->processes_ok) {
        puts("Windows 프로세스 정보를 가져오지 못했습니다.");
        return;
    }

    puts("       PID     RAM(MiB)      CPU");
    puts("  막대: 이 목록의 1위 대비 상대 크기");
    for (size_t i = 0; i < snapshot->process_count && i < PROCESS_LIMIT; ++i)
        report_process(&snapshot->processes[i], snapshot->processes[i].working_set,
                       snapshot->processes[0].working_set);
    if (snapshot->skipped || snapshot->enumeration_errors)
        printf("일부 누락 가능 (조회 중 제외 %" PRIu64 "개, 열거 오류 %" PRIu64 "건)\n",
               snapshot->skipped, snapshot->enumeration_errors);
    puts("RAM 열은 작업 집합, 즉 프로세스가 RAM에 올려 둔 데이터입니다. 공유 데이터는 여러 프로세스에 표시될 수 있습니다.");
    puts("CPU는 측정 구간의 PC 전체 처리 능력 대비 평균 비율입니다. - 표시는 측정 불가입니다.");
}

void report_cpu(const Snapshot *snapshot)
{
    puts("\nWindows 전체 CPU (컴퓨터의 처리 장치)");
    if (snapshot->cpu_count) {
        double sum = 0.0;
        printf("유효 구간 %zu/%d (약 1초 간격):", snapshot->cpu_count, CPU_SAMPLE_COUNT);
        for (size_t i = 0; i < snapshot->cpu_count; ++i) {
            printf(" %.1f%%", snapshot->cpu_samples[i]);
            sum += snapshot->cpu_samples[i];
        }
        printf("\n유효 구간 평균: %.1f%% ", sum / snapshot->cpu_count);
        gauge(sum / snapshot->cpu_count, 100, 12);
        LoadState state = diagnose_cpu(snapshot);
        puts(state == LOAD_HIGH_ALL ? " 고부하" : state == LOAD_HIGH_SOME ? " 일부 상승" :
             state == LOAD_NORMAL ? " 정상 범위" : " 판정 보류");
    } else {
        puts("전체 CPU 사용률: 측정 불가");
    }
    if (snapshot->logical_processors)
        printf("논리 프로세서 수 (Windows가 인식한 처리 단위): %" PRIu32 "\n",
               snapshot->logical_processors);
    else
        puts("논리 프로세서 수: 측정 불가");

    printf("\nWindows CPU 사용량 상위 %d개 프로세스\n", PROCESS_LIMIT);
    const ProcessInfo *ranked[PROCESS_LIMIT];
    size_t count = top_cpu_processes(snapshot, ranked);
    if (!count) {
        puts("프로세스 CPU 활동: 측정 불가");
        return;
    }

    puts("       PID     RAM(MiB)      CPU");
    puts("  막대: 이 목록의 1위 대비 상대 크기");
    for (size_t i = 0; i < count; ++i)
        report_process(ranked[i], ranked[i]->cpu_percent, ranked[0]->cpu_percent);
    puts("CPU 비율 = 늘어난 CPU 시간 ÷ (실제 경과 시간 × 논리 프로세서 수) × 100.");
    puts("측정 구간 전체에서 CPU 활동을 읽을 수 있었던 프로세스만 순위에 포함합니다.");
}

void report_advice(const Snapshot *snapshot)
{
    LoadState memory = diagnose_memory(snapshot);
    LoadState cpu = diagnose_cpu(snapshot);
    puts("\n문제 원인 및 개선 권장 사항");

    if (memory == LOAD_UNKNOWN) {
        puts("RAM: 측정 불가. 잠시 후 다시 진단해 보세요.");
    } else if (memory == LOAD_HIGH_ALL) {
        printf("RAM: 메모리 압박 가능성이 있습니다. 사용률 %.1f%%, 사용 가능 %.2f GiB "
               "(기준: %.0f%% 이상 또는 %.0f GiB 미만).\n",
               snapshot_usage(snapshot), snapshot->available_kib / 1048576.0,
               RAM_HIGH_PERCENT, RAM_LOW_AVAILABLE_KIB / 1048576.0);
        if (snapshot->processes_ok) {
            const ProcessInfo *first = &snapshot->processes[0];
            printf("먼저 살펴볼 항목: %s (PID %" PRIu32 ", 작업 집합 %.2f MiB). "
                   "메모리 분석에서 다른 상위 항목도 확인하세요.\n",
                   first->name, first->pid, first->working_set / 1048576.0);
            printf("  %s · %s\n", process_description(first->name), process_caution(first->name));
        } else {
            puts("프로세스 목록을 읽지 못했습니다. Windows 작업 관리자의 메모리 열에서 사용 중인 앱을 확인해 보세요.");
        }
        puts("현재 쓰는 앱인지 확인하세요. 사용하지 않는 앱이나 탭은 작업을 저장한 뒤 정상적으로 닫을 수 있습니다.");
        puts("역할을 모르는 항목이나 Windows·다른 작업에서 쓰는 항목은 그대로 두세요.");
    } else if (memory == LOAD_LIMITED) {
        printf("RAM: " RAM_INTEREST_LABEL " (사용률 %.1f%%, 사용 가능 %.2f GiB).\n",
               snapshot_usage(snapshot), snapshot->available_kib / 1048576.0);
        puts("현재 수치는 심각한 메모리 압박 기준 미만입니다.");
        puts("사용하지 않는 앱이나 탭이 있는지 확인하고, 평소 작업을 할 때 다시 진단해 보세요.");
    } else {
        puts("RAM: 이번 측정에서 메모리 압박 기준에 해당하지 않았습니다.");
    }

    switch (cpu) {
    case LOAD_LIMITED:
    case LOAD_UNKNOWN:
        printf("CPU: 유효 구간 %zu/%d로 고부하 지속 여부를 판단할 수 없습니다. 다시 진단해 보세요.\n",
               snapshot->cpu_count, CPU_SAMPLE_COUNT);
        break;
    case LOAD_HIGH_ALL: {
        printf("CPU: 측정한 %d개 구간 모두 %.0f%% 이상으로, 측정 중 높은 사용률이 이어졌습니다.\n",
               CPU_SAMPLE_COUNT, CPU_HIGH_PERCENT);
        const ProcessInfo *ranked[PROCESS_LIMIT];
        if (top_cpu_processes(snapshot, ranked) && ranked[0]->cpu_percent > 0) {
            printf("먼저 살펴볼 항목: %s (PID %" PRIu32 ", 측정 구간 평균 %.2f%%).\n",
                   ranked[0]->name, ranked[0]->pid, ranked[0]->cpu_percent);
            printf("  %s · %s\n", process_description(ranked[0]->name), process_caution(ranked[0]->name));
        } else {
            puts("작업 관리자의 CPU 열을 열어 현재 활동이 높은 프로그램을 확인해 보세요.");
        }
        puts("업데이트, 빌드, 영상 처리 등 진행 중인 작업이 있는지 확인하고, 작업을 마친 뒤 다시 진단해 보세요.");
        puts("중단하면 작업이 손실되거나 업데이트가 실패할 수 있으므로 먼저 작업을 저장하고 진행 상태를 확인하세요.");
        break;
    }
    case LOAD_HIGH_SOME:
        printf("CPU: 일부 구간만 %.0f%% 이상이었습니다. 느려짐이 이어질 때 다시 진단해 보세요.\n",
               CPU_HIGH_PERCENT);
        break;
    case LOAD_NORMAL:
        printf("CPU: 측정한 모든 구간이 고부하 기준 %.0f%% 미만입니다.\n", CPU_HIGH_PERCENT);
        break;
    }
    if (memory == LOAD_NORMAL && cpu == LOAD_NORMAL)
        puts("이번 RAM과 CPU 측정 결과로는 별도의 개선 조치가 필요해 보이지 않습니다.");
    for (size_t i = 0; i < DRIVE_COUNT; ++i) {
        if (diagnose_drive(&snapshot->drives[i]) == LOAD_HIGH_ALL)
            printf("저장공간 %c: 남은 용량이 5 GiB 또는 전체의 10%% 미만입니다. 메뉴 4에서 큰 파일을 살펴보세요.\n",
                   (int)('A' + i));
    }
    if (memory == LOAD_HIGH_ALL || memory == LOAD_LIMITED) {
        puts("재진단에서도 RAM 부족이 반복되고 앱을 정리한 뒤에도 부족할 때만 증설을 검토하세요.");
        puts("이 진단으로는 실제 증설 가능 여부를 알 수 없습니다. PC 모델의 사양을 확인하세요.");
    }
    puts("짧은 CPU·RAM·저장공간 측정만으로 체감 느려짐의 모든 원인을 알 수는 없습니다.");
}
