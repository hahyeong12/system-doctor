#define _POSIX_C_SOURCE 200809L
#include "programs.h"
#include "diagnosis.h"
#include "runner.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char script[] = {
#include "programs_script.h"
    0
};

static bool matches(const char *text, const char *filter)
{
    size_t length = strlen(filter);
    for (; *text || !length; ++text)
        if (!strncasecmp(text, filter, length))
            return true;
    return false;
}

static void show_activity(const Snapshot *snapshot, const char *name)
{
    const ProcessInfo *first = NULL;
    size_t count = 0;
    if (*name && snapshot->processes_ok) {
        for (size_t i = 0; i < snapshot->process_count; ++i) {
            const ProcessInfo *p = &snapshot->processes[i];
            if (!strcasecmp(name, p->name)) {
                if (!first)
                    first = p;
                ++count;
            }
        }
        if (!first) {
            puts("    이번 목록에 연결된 실행 프로세스가 없습니다.");
            return;
        }
        printf("    이름이 일치하는 프로세스 %zu개\n    RAM 상위 1개 %.1f MiB", count,
               first->working_set / 1048576.0);
        if (first->cpu_ok)
            printf(" · CPU %.2f%%", first->cpu_percent);
        else
            fputs(" · CPU 측정 불가", stdout);
        putchar('\n');
    } else {
        puts("    실행 정보 연결: 확인 필요");
    }
}

static bool split(char *line, char *fields[8])
{
    for (size_t i = 0; i < 7; ++i) {
        fields[i] = line;
        line = strchr(line, '\t');
        if (!line)
            return false;
        *line++ = '\0';
    }
    fields[7] = line;
    return !strchr(line, '\t');
}

static const char *known_or_missing(const char *value)
{
    return *value ? value : "정보 없음";
}

int show_programs(const Snapshot *snapshot, const char *filter)
{
    CommandResult result;
    char error[256];
    if (powershell_run(script, &result, error, sizeof(error)) < 0)
        return -1;

    char *state;
    char *line = strtok_r(result.out, "\r\n", &state);
    if (result.signaled || result.exit_code || !line ||
        (strcmp(line, "PROGRAMS|0") && strcmp(line, "PROGRAMS|1"))) {
        command_result_free(&result);
        return -1;
    }
    bool partial = !strcmp(line, "PROGRAMS|1"), complete = false;
    size_t matched = 0;
    puts("\n설치 프로그램 · 정보 조회만 지원");
    puts("실행 정보는 최근 진단에서 같은 이름으로 관측된 항목입니다.");
    while ((line = strtok_r(NULL, "\r\n", &state))) {
        if (!strcmp(line, "PROGRAMS|END")) {
            complete = true;
            break;
        }
        char *field[8];
        if (!split(line, field))
            break;
        if (!matches(field[0], filter) && !matches(field[1], filter))
            continue;
        if (++matched > 15)
            continue;

        const char *category = !strcmp(field[7], "P") ? "보호 대상" :
                               !strcmp(field[7], "A") ? "일반 앱" : "확인 필요";
        printf("\n  %s · %s\n    제작사: %s\n    버전: %s · 범위: %s\n",
               field[0], category, known_or_missing(field[1]), known_or_missing(field[2]), field[3]);
        if (*field[4])
            printf("    등록된 설치 날짜: %s\n", field[4]);
        if (*field[5])
            printf("    역할: %s\n", process_description(field[5]));
        show_activity(snapshot, field[5]);
        printf("    시작 등록: %s\n", !strcmp(field[6], "Y") ? "실행 파일 이름 일치" :
               !strcmp(field[6], "N") ? "조회 범위에 일치 항목 없음" : "확인 필요");
        if (!strcmp(field[7], "P"))
            puts(*field[5] ? "    연결된 앱에 영향을 줄 수 있는 서비스입니다." :
                             "    시스템 구성 요소 또는 보안·업데이트 관련 등록입니다.");
        else if (!strcmp(field[7], "A"))
            puts("    이 앱이 지금 필요한지, 로그인 시 시작해야 하는지 확인하세요.");
        else
            puts("    역할 또는 제작사 확인이 필요합니다. 현재 사용 여부도 확인하세요.");
    }
    if (!matched)
        puts("  검색 조건에 맞는 등록 항목이 없습니다.");
    if (matched > 15)
        printf("  일치 %zu개 중 15개 표시. 이름이나 제작사로 좁혀 보세요.\n", matched);
    if (partial)
        puts("  접근 제한 또는 조회 한도로 일부 등록 정보가 빠졌습니다.");
    puts("시작 등록은 활성 여부와 다를 수 있습니다. 설치 날짜는 사용 기록이 아닙니다.");
    command_result_free(&result);
    return complete ? 0 : -1;
}
