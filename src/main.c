#include "actions.h"
#include "collector.h"
#include "comparison.h"
#include "diagnosis.h"
#include "report.h"
#include "report_file.h"
#include "storage.h"

#include <errno.h>
#include <inttypes.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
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
    if (choice == '2')
        report_cpu(snapshot);
    if (choice == '1' || choice == '4')
        report_advice(snapshot);
    if (choice == '1')
        puts("자세한 원인과 조치는 메뉴 4에서 확인할 수 있습니다.");
}

/* A line that exceeds the buffer is discarded in full. */
static int read_line(char *input, size_t size)
{
    size_t length = 0;
    int invalid = 0;
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
        if (c == '\0' || length == size - 1)
            invalid = 1;
        else
            input[length++] = (char)c;
    }
    if (invalid)
        return -1;
    if (c == EOF && length == 0)
        return 0;
    if (length && input[length - 1] == '\r')
        --length;
    input[length] = '\0';
    return 1;
}

static int select_action(WindowsAction *action, FileScan *scan, size_t *selected,
                         const Snapshot *snapshot, ProcessInfo *app)
{
    char input[64];
    puts("\n개선 도구\n  A. Windows 시작 프로그램 설정 열기"
         "\n  B. Windows 작업 관리자 열기"
         "\n  C. 전용 테스트 프로세스 종료 시연\n  D. 다운로드 파일 한 개 휴지통으로 이동\n  E. 지원되는 앱에 정상 종료 요청\n  F. 현재 사용자 시작 항목 보기\n  Enter. 돌아가기");
    fputs("선택: ", stdout);
    fflush(stdout);
    if (read_line(input, sizeof(input)) != 1)
        return 0;
    if (!strcmp(input, "A") || !strcmp(input, "a")) {
        *action = ACTION_STARTUP_SETTINGS;
    } else if (!strcmp(input, "B") || !strcmp(input, "b")) {
        *action = ACTION_TASK_MANAGER;
    } else if (!strcmp(input, "C") || !strcmp(input, "c")) {
        puts("30초 뒤 자체 종료되는 전용 PowerShell 테스트를 새로 실행하고 즉시 강제 종료합니다.");
        puts("강제 종료는 저장 기회를 주지 않는 조치입니다. 이 시연의 대상에는 사용자 작업이 없습니다.");
        fputs("실행하려면 TEST를 입력하세요 (기본값은 취소): ", stdout);
        fflush(stdout);
        if (read_line(input, sizeof(input)) != 1 || strcmp(input, "TEST")) {
            puts("테스트 조치를 취소했습니다.");
            return 0;
        }
        *action = ACTION_TEST_PROCESS;
    } else if (!strcmp(input, "D") || !strcmp(input, "d")) {
        if (!scan->count) {
            puts("메뉴 3에서 다운로드 후보를 먼저 검색하세요.");
            return 0;
        }
        print_candidates(scan);
        fputs("파일 번호 (Enter. 취소): ", stdout);
        fflush(stdout);
        if (read_line(input, sizeof(input)) != 1 || !input[0])
            return 0;
        char *end;
        errno = 0;
        unsigned long index = strtoul(input, &end, 10);
        if (errno || *end || !index || index > scan->count) {
            puts("표시된 파일 번호를 입력하세요.");
            return 0;
        }
        const FileCandidate *item = &scan->items[index - 1];
        printf("위치: %s\\%s\n크기: %" PRIu64 "바이트 · 수정: %s UTC\n",
               scan->root, item->name, item->bytes, item->modified);
        puts("선택한 파일 한 개를 휴지통으로 이동합니다. 여유 공간이 즉시 늘지 않을 수 있습니다.");
        fputs("승인하려면 RECYCLE을 입력하세요 (기본값은 취소): ", stdout);
        fflush(stdout);
        if (read_line(input, sizeof(input)) != 1 || strcmp(input, "RECYCLE")) {
            puts("파일 정리를 취소했습니다.");
            return 0;
        }
        *selected = index - 1;
        *action = ACTION_RECYCLE_FILE;
    } else if (!strcmp(input, "E") || !strcmp(input, "e")) {
        size_t displayed = 0;
        for (size_t i = 0; i < snapshot->process_count && displayed < PROCESS_LIMIT; ++i) {
            const ProcessInfo *candidate = &snapshot->processes[i];
            if (!app_is_candidate(candidate))
                continue;
            printf("  PID %" PRIu32 " · %s · RAM %.2f MiB", candidate->pid, candidate->name,
                   candidate->working_set / 1048576.0);
            if (candidate->cpu_ok)
                printf(" · CPU %.2f%%", candidate->cpu_percent);
            putchar('\n');
            ++displayed;
        }
        if (!displayed) {
            puts("지원 앱을 확인하려면 메뉴 1에서 진단하세요.");
            return 0;
        }
        fputs("앱 PID (Enter. 취소): ", stdout);
        fflush(stdout);
        if (read_line(input, sizeof(input)) != 1 || !input[0] ||
            strspn(input, "0123456789") != strlen(input))
            return 0;
        errno = 0;
        unsigned long pid = strtoul(input, NULL, 10);
        if (errno || !pid || pid > UINT32_MAX)
            return 0;
        displayed = 0;
        for (size_t i = 0; i < snapshot->process_count && displayed < PROCESS_LIMIT; ++i) {
            const ProcessInfo *candidate = &snapshot->processes[i];
            if (!app_is_candidate(candidate))
                continue;
            ++displayed;
            if (candidate->pid == pid) {
                *app = *candidate;
                break;
            }
        }
        if (!app->pid) {
            puts("표시된 PID만 선택할 수 있습니다.");
            return 0;
        }
        printf("%s (PID %" PRIu32 ") · RAM %.2f MiB. 진행 중인 작업과 파일을 먼저 저장하세요.\n",
               app->name, app->pid, app->working_set / 1048576.0);
        if (app->cpu_ok)
            printf("최근 CPU %.2f%%\n", app->cpu_percent);
        fputs("창 닫기를 요청하려면 CLOSE를 입력하세요 (기본값은 취소): ", stdout);
        fflush(stdout);
        if (read_line(input, sizeof(input)) != 1 || strcmp(input, "CLOSE")) {
            puts("앱 종료 요청을 취소했습니다.");
            return 0;
        }
        *action = ACTION_CLOSE_APP;
    } else if (!strcmp(input, "F") || !strcmp(input, "f")) {
        puts("현재 사용자 시작 폴더 및 Run 등록 이름 (읽기 전용)");
        if (report_user_startup() < 0)
            puts("시작 항목을 조회하지 못했습니다.");
        puts("실제 활성 상태와 변경은 A에서 Windows 시작 프로그램 설정으로 확인하세요.");
        return 0;
    } else {
        if (*input)
            puts("표시된 개선 작업을 선택하세요.");
        return 0;
    }
    return 1;
}

static void task_manager_targets(const Snapshot *snapshot)
{
    if (snapshot->processes_ok) {
        const ProcessInfo *first = &snapshot->processes[0];
        printf("메모리 목록의 첫 항목: %s (PID %" PRIu32 ")\n", first->name, first->pid);
    }
    const ProcessInfo *ranked[PROCESS_LIMIT];
    if (top_cpu_processes(snapshot, ranked)) {
        const ProcessInfo *first = ranked[0];
        printf("CPU 목록의 첫 항목: %s (PID %" PRIu32 ")\n", first->name, first->pid);
    }
    puts("작업 관리자의 세부 정보에서 이름과 PID를 함께 확인하세요. 진단 이후에는 PID가 달라질 수 있습니다.");
}

static int perform_action(WindowsAction action, const Snapshot *snapshot)
{
    if (action == ACTION_STARTUP_SETTINGS)
        puts("로그인할 때 자동으로 실행할 필요가 없는지 먼저 확인하고, 원하는 항목만 Windows에서 직접 변경하세요.");
    else if (action == ACTION_TASK_MANAGER)
        task_manager_targets(snapshot);

    uint32_t pid;
    if (windows_action(action, &pid) < 0) {
        if (action == ACTION_TEST_PROCESS)
            puts("테스트 프로세스 종료를 확인하지 못했습니다. 전용 테스트가 시작됐다면 자체 종료됩니다.");
        else
            puts("Windows 화면 열기 요청에 실패했습니다.");
        return 0;
    }

    if (action == ACTION_TEST_PROCESS)
        printf("전용 테스트 프로세스 종료를 확인했습니다 (PID %" PRIu32 ").\n", pid);
    else
        puts("Windows에 화면 열기를 요청했습니다.");
    return 1;
}

static void print_comparison(const Snapshot *snapshot, const Comparison *comparison)
{
    char text[COMPARISON_BUFFER_SIZE];
    Measurement current = measurement_from(snapshot);
    int length = format_comparison(text, sizeof(text), comparison, &current);
    puts("\n전후 비교");
    if (length >= 0 && (size_t)length < sizeof(text))
        fputs(text, stdout);
    else
        puts("비교 결과를 표시하지 못했습니다.");
}

static void save_current_report(const Snapshot *snapshot, const Comparison *comparison)
{
    char filename[128];
    Measurement current = measurement_from(snapshot);
    if (save_report(&current, comparison, filename, sizeof(filename)) == 0)
        printf("보고서를 저장했습니다 (%s).\n", filename);
    else
        printf("보고서를 저장하지 못했습니다 (%s). reports 디렉터리 권한을 확인하세요.\n",
               strerror(errno));
}

int main(int argc, char *argv[])
{
    setlocale(LC_CTYPE, "");
    Snapshot snapshot = {0};
    if (argc == 2 && strcmp(argv[1], "--test-close-dummy") == 0) {
        int status = close_app_probe();
        puts(status == 0 ? "전용 테스트 창의 정상 종료 및 시작 시각 불일치 거부 확인" :
                           "전용 테스트 창의 정상 종료를 확인하지 못했습니다.");
        return status == 0 ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--test-recycle-dummy") == 0) {
        int status = recycle_probe();
        puts(status == 0 ? "전용 더미 파일 휴지통 이동 및 식별 불일치 거부 확인" :
                           "전용 더미 파일 휴지통 이동을 확인하지 못했습니다.");
        return status == 0 ? 0 : 1;
    }
    if (argc == 2 && strcmp(argv[1], "--scan-downloads") == 0) {
        FileScan scan = {0};
        if (scan_downloads(&scan) < 0) {
            puts("다운로드 폴더를 검사하지 못했습니다.");
            return 1;
        }
        print_candidates(&scan);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--once") == 0) {
        int status = 1;
        if (refresh(&snapshot)) {
            show(&snapshot, '1');
            report_memory(&snapshot);
            report_processes(&snapshot);
            report_cpu(&snapshot);
            report_storage(&snapshot);
            if (snapshot.memory_ok && snapshot.processes_ok &&
                snapshot.cpu_count == CPU_SAMPLE_COUNT)
                status = 0;
        }
        snapshot_free(&snapshot);
        return status;
    }
    if (argc != 1) {
        fprintf(stderr, "사용법: %s [--once | --scan-downloads | --test-recycle-dummy | --test-close-dummy]\n", argv[0]);
        return 2;
    }

    char input[64];
    int have_snapshot = 0;
    Comparison comparison = {0};
    FileScan scan = {0};
    for (;;) {
        fputs("\n0. 종료\n1. 내 PC 종합 진단\n2. CPU·메모리 상세 분석\n"
              "3. 저장공간 및 정리 후보 분석\n4. 문제 원인과 해결 방법\n5. 개선 작업 실행\n6. 개선 전후 비교\n7. 결과 보고서 저장\n선택: ", stdout);
        fflush(stdout);
        int line_status = read_line(input, sizeof(input));
        if (line_status == 0)
            break;
        if (line_status < 0) {
            puts("표시된 메뉴 번호를 입력하세요.");
            continue;
        }
        char choice = input[0];
        if (choice == '\0' || input[1] != '\0' || choice < '0' || choice > '7') {
            puts("표시된 메뉴 번호를 입력하세요.");
            continue;
        }
        if (choice == '0')
            break;
        if (choice == '5') {
            WindowsAction action;
            size_t selected = 0;
            ProcessInfo app = {0};
            if (select_action(&action, &scan, &selected, &snapshot, &app)) {
                puts("조치 직전의 RAM·CPU·저장공간을 측정합니다.");
                have_snapshot = refresh(&snapshot);
                comparison = (Comparison){
                    .before = measurement_from(&snapshot),
                    .baseline_set = true,
                    .action_attempted = true,
                    .action = action
                };
                if (action == ACTION_RECYCLE_FILE) {
                    comparison.action_success = recycle_candidate(&scan, selected) == 0;
                    puts(comparison.action_success ? "파일을 휴지통으로 이동했습니다." :
                         "휴지통 이동을 확인하지 못했습니다. 경로 또는 파일이 변경되었을 수 있습니다.");
                    scan.count = 0;
                } else if (action == ACTION_CLOSE_APP) {
                    AppCloseResult result = close_user_app(&app);
                    comparison.action_success = result == APP_EXITED;
                    comparison.action_pending = result == APP_REQUESTED;
                    puts(result == APP_EXITED ? "앱이 정상 종료됐습니다." :
                         result == APP_REQUESTED ? "창 닫기를 요청했지만 아직 종료되지 않았습니다." :
                         "창 닫기 요청을 거부했거나 보내지 못했습니다.");
                } else {
                    comparison.action_success = perform_action(action, &snapshot);
                }
                puts("조치 결과를 비교하려면 메뉴 6을 선택하세요.");
            }
            continue;
        }
        if (choice == '3') {
            if (!have_snapshot)
                have_snapshot = refresh(&snapshot);
            report_storage(&snapshot);
            puts("기본 다운로드 폴더 바로 아래만 읽습니다. 검사하려면 D (Enter. 돌아가기).");
            fflush(stdout);
            if (read_line(input, sizeof(input)) == 1 && (!strcmp(input, "D") || !strcmp(input, "d"))) {
                if (scan_downloads(&scan) == 0)
                    print_candidates(&scan);
                else
                    puts("다운로드 폴더 검사 실패. 이전 목록은 유지됩니다.");
            }
            continue;
        }
        if (choice == '6') {
            if (!comparison.baseline_set && !have_snapshot) {
                have_snapshot = refresh(&snapshot);
                if (!have_snapshot)
                    continue;
            }
            if (have_snapshot && (!comparison.baseline_set ||
                (!comparison.action_attempted && comparison.after_attempted))) {
                comparison.before = measurement_from(&snapshot);
                comparison.baseline_set = true;
            }
            have_snapshot = refresh(&snapshot);
            comparison.after_attempted = true;
            print_comparison(&snapshot, &comparison);
            continue;
        }
        if (!have_snapshot || choice == '1') {
            have_snapshot = refresh(&snapshot);
            comparison.after_attempted = comparison.baseline_set;
        }
        if (choice == '7') {
            if (have_snapshot)
                save_current_report(&snapshot, &comparison);
            else
                puts("저장할 진단 결과가 없습니다.");
            continue;
        }
        if (have_snapshot)
            show(&snapshot, choice);
    }
    snapshot_free(&snapshot);
    return ferror(stdin) ? 1 : 0;
}
