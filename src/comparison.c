#define _POSIX_C_SOURCE 200809L
#include "comparison.h"

#include <stdio.h>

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
        return comparison->action_success ? "파일 한 개 휴지통 이동 확인" :
                                            "휴지통 이동 미확인";
    case ACTION_TEST_PROCESS:
        return comparison->action_success ? "전용 테스트 프로세스 종료 확인" :
                                            "전용 테스트 프로세스 종료 미확인";
    }
    return "알 수 없는 조치";
}

int format_comparison(char *text, size_t size, const Comparison *comparison,
                      const Measurement *after)
{
    if (!comparison->baseline_set)
        return snprintf(text, size, "조치: %s\n전후 비교: 기준값 없음\n", action_description(comparison));

    char before_time[64], after_time[64];
    char ram[320], cpu[200];
    const Measurement *before = &comparison->before;
    if (!comparison->after_attempted)
        return snprintf(text, size, "조치: %s\n기준 측정: %s\n전후 비교: 메뉴 6에서 다시 측정하세요.\n",
                        action_description(comparison), measurement_time(before->collected_at, before_time));

    if (before->memory_ok && after->memory_ok && before->total_kib == after->total_kib) {
        const double gib = 1048576.0;
        double before_used = (before->total_kib - before->available_kib) / gib;
        double after_used = (after->total_kib - after->available_kib) / gib;
        double before_available = before->available_kib / gib;
        double after_available = after->available_kib / gib;
        snprintf(ram, sizeof(ram),
                 "RAM 사용량: %.2f → %.2f GiB (%+.2f GiB)\n"
                 "RAM 사용 가능량: %.2f → %.2f GiB (%+.2f GiB)\n",
                 before_used, after_used, after_used - before_used,
                 before_available, after_available, after_available - before_available);
    } else {
        snprintf(ram, sizeof(ram), "RAM 변화량: 비교 불가 (%s)\n",
                 before->memory_ok && after->memory_ok ? "전체 RAM 용량이 달라짐" : "측정값 누락");
    }

    if (before->cpu_count == CPU_SAMPLE_COUNT && after->cpu_count == CPU_SAMPLE_COUNT) {
        snprintf(cpu, sizeof(cpu), "CPU 평균: %.1f%% → %.1f%% (%+.1f 퍼센트포인트)\n",
                 before->cpu_percent, after->cpu_percent, after->cpu_percent - before->cpu_percent);
    } else {
        snprintf(cpu, sizeof(cpu), "CPU 변화량: 비교 불가 (유효 구간 %zu → %zu / %d)\n",
                 before->cpu_count, after->cpu_count, CPU_SAMPLE_COUNT);
    }

    return snprintf(text, size, "조치: %s\n기준 측정: %s\n최근 측정: %s\n%s%s"
                    "표시값과 변화량은 각각 반올림합니다. CPU는 짧은 구간의 평균입니다.\n"
                    "다른 작업도 수치에 영향을 주므로 RAM 차이를 특정 조치의 효과로 판단할 수 없습니다.\n",
                    action_description(comparison), measurement_time(before->collected_at, before_time),
                    measurement_time(after->collected_at, after_time), ram, cpu);
}
