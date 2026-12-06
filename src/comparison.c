#define _POSIX_C_SOURCE 200809L
#include "comparison.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

Measurement measurement_from(const Snapshot *snapshot)
{
    Measurement measured = {
        .collected_at = snapshot->collected_at,
        .total_kib = snapshot->total_kib,
        .available_kib = snapshot->available_kib,
        .memory_ok = snapshot->memory_ok,
        .cpu_count = snapshot->cpu_count,
        .memory_state = diagnose_memory(snapshot),
        .cpu_state = diagnose_cpu(snapshot)
    };
    memcpy(measured.drives, snapshot->drives, sizeof(measured.drives));
    if (snapshot->cpu_count == CPU_SAMPLE_COUNT) {
        for (size_t i = 0; i < snapshot->cpu_count; ++i)
            measured.cpu_percent += snapshot->cpu_samples[i];
        measured.cpu_percent /= CPU_SAMPLE_COUNT;
    }
    return measured;
}

const char *measurement_time(time_t collected_at, char buffer[64])
{
    struct tm local;
    if (collected_at > 0 && localtime_r(&collected_at, &local) &&
        strftime(buffer, 64, "%Y-%m-%d %H:%M:%S %z", &local))
        return buffer;
    return "수집 시각 없음";
}

static const char *action_description(const Comparison *comparison)
{
    if (!comparison->action_attempted)
        return "기록된 실행 없음";
    switch (comparison->action) {
    case ACTION_STARTUP_SETTINGS:
        return comparison->action_success ? "시작 프로그램 화면 열기 요청 완료" :
                                            "시작 프로그램 화면 열기 요청 실패";
    case ACTION_TASK_MANAGER:
        return comparison->action_success ? "작업 관리자 열기 요청 완료" :
                                            "작업 관리자 열기 요청 실패";
    case ACTION_CLOSE_APP:
        if (comparison->action_success)
            return "사용자 앱 정상 종료 확인";
        return comparison->action_pending ? "사용자 앱에 창 닫기 요청 · 종료 미확인" :
                                            "사용자 앱 창 닫기 요청 거부 또는 실패";
    case ACTION_RECYCLE_FILE:
        if (!comparison->recycle.succeeded)
            return "휴지통 이동 미확인";
        return comparison->recycle.failed ? "일부 파일 휴지통 이동 확인" :
                                            "선택 파일 휴지통 이동 확인";
    case ACTION_TEST_PROCESS:
        return comparison->action_success ? "전용 테스트 프로세스 종료 확인" :
                                            "전용 테스트 프로세스 종료 미확인";
    }
    return "알 수 없는 조치";
}

static void append(char *text, size_t capacity, size_t *used, const char *format, ...)
{
    if (*used >= capacity)
        return;
    va_list args;
    va_start(args, format);
    int count = vsnprintf(text + *used, capacity - *used, format, args);
    va_end(args);
    if (count < 0 || (size_t)count >= capacity - *used)
        *used = capacity;
    else
        *used += (size_t)count;
}

static void append_row(char *text, size_t capacity, size_t *used, const char *label,
                       bool comparable, double before, double after, const char *unit,
                       const char *delta_unit)
{
    if (!comparable) {
        append(text, capacity, used, "%-10s  비교 불가\n", label);
        return;
    }
    char left[32], right[32], change[32];
    snprintf(left, sizeof(left), "%.2f%s", before, unit);
    snprintf(right, sizeof(right), "%.2f%s", after, unit);
    double delta = after - before;
    if (delta > -0.005 && delta < 0.005)
        snprintf(change, sizeof(change), "0.00%s", delta_unit);
    else
        snprintf(change, sizeof(change), "%+.2f%s", delta, delta_unit);
    append(text, capacity, used, "%-10s %12s %12s %12s\n", label, left, right, change);
}

int format_comparison(char *text, size_t size, const Comparison *comparison,
                      const Measurement *after)
{
    if (!comparison->baseline_set)
        return snprintf(text, size, "조치: %s\n전후 비교: 첫 측정 없음\n",
                        action_description(comparison));

    char before_time[64], after_time[64];
    const Measurement *before = &comparison->before;
    if (!comparison->after_attempted)
        return snprintf(text, size, "조치: %s\n첫 측정: %s\n전후 비교: 메뉴 5에서 다시 측정하세요.\n",
                        action_description(comparison), measurement_time(before->collected_at, before_time));

    size_t used = 0;
    append(text, size, &used, "조치: %s\n이전: %s\n이후: %s\n",
           action_description(comparison), measurement_time(before->collected_at, before_time),
           measurement_time(after->collected_at, after_time));
    if (comparison->action_attempted && comparison->action == ACTION_RECYCLE_FILE) {
        const RecycleSummary *recycle = &comparison->recycle;
        append(text, size, &used, "휴지통 이동 성공 %zu개 · 실패/미확인 %zu개\n"
               "선택한 파일 합계: %" PRIu64 "바이트\n"
               "이동이 확인된 파일 합계: %" PRIu64 "바이트\n"
               "실제 남은 공간 변화는 드라이브별 GiB 행에서 확인하세요.\n",
               recycle->succeeded, recycle->failed, recycle->selected_bytes, recycle->recycled_bytes);
    }
    append(text, size, &used, "\n   항목              이전          이후          변화\n");
    const double gib = 1048576.0;
    bool ram_ok = before->memory_ok && after->memory_ok && before->total_kib &&
                  before->total_kib == after->total_kib;
    double ram_before = ram_ok ? (before->total_kib - before->available_kib) / gib : 0;
    double ram_after = ram_ok ? (after->total_kib - after->available_kib) / gib : 0;
    append_row(text, size, &used, "RAM %", ram_ok,
               ram_ok ? 100.0 * ram_before / (before->total_kib / gib) : 0,
               ram_ok ? 100.0 * ram_after / (after->total_kib / gib) : 0, "%", " pp");
    append_row(text, size, &used, "RAM GiB", ram_ok,
               before->available_kib / gib, after->available_kib / gib, "", "");
    append_row(text, size, &used, "CPU %", before->cpu_count == CPU_SAMPLE_COUNT &&
               after->cpu_count == CPU_SAMPLE_COUNT,
               before->cpu_percent, after->cpu_percent, "%", " pp");

    bool found_disk = false;
    for (size_t i = 0; i < DRIVE_COUNT; ++i) {
        const DriveInfo *first = &before->drives[i], *second = &after->drives[i];
        if (!first->total_bytes && !second->total_bytes)
            continue;
        found_disk = true;
        char label[12];
        snprintf(label, sizeof(label), "%c: GiB", (int)('A' + i));
        append_row(text, size, &used, label,
                   first->serial && first->serial == second->serial &&
                   first->total_bytes == second->total_bytes,
                   first->free_bytes / 1073741824.0, second->free_bytes / 1073741824.0, "", "");
    }
    if (!found_disk)
        append_row(text, size, &used, "Disk GiB", false, 0, 0, "", "");

    append(text, size, &used, "RAM %%는 사용률, GiB 행은 사용 가능량입니다. pp는 퍼센트포인트입니다.\n"
           "비교 불가는 측정 누락 또는 용량·드라이브 식별자 변경을 뜻합니다.\n"
           "표시값과 변화량은 각각 반올림합니다. CPU는 짧은 구간의 평균입니다.\n"
           "다른 작업도 수치에 영향을 줍니다. 변화량을 조치 자체의 효과로 판단할 수 없습니다.\n");
    return (int)used;
}
