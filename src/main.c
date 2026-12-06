#include "actions.h"
#include "collector.h"
#include "comparison.h"
#include "diagnosis.h"
#include "report.h"
#include "programs.h"
#include "report_file.h"
#include "storage.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    DriveInfo drives[DRIVE_COUNT];
    time_t collected_at;
} StorageReading;

static int refresh(Snapshot *snapshot, StorageReading *storage)
{
    char error[256];

    snapshot_free(snapshot);
    puts("\nWindows 시스템 진단 중 (CPU 표본 수집에 몇 초가 걸립니다)");
    fflush(stdout);
    if (collect_windows(snapshot, error, sizeof(error)) < 0) {
        fprintf(stderr, "진단 실패: %s\n", error);
        return 0;
    }
    if (storage) {
        for (size_t i = 0; i < DRIVE_COUNT; ++i) {
            if (snapshot->drives[i].total_bytes) {
                memcpy(storage->drives, snapshot->drives, sizeof(storage->drives));
                storage->collected_at = snapshot->collected_at;
                break;
            }
        }
    }
    return 1;
}

static void show_latest_storage(StorageReading *reading)
{
    if (collect_disks(reading->drives, &reading->collected_at) < 0)
        puts(reading->collected_at ? "저장공간 갱신 실패 · 이전 측정값입니다." :
                                   "저장공간 갱신 실패 · 이전 측정값도 없습니다.");
    char timestamp[64];
    if (reading->collected_at)
        printf("저장공간 수집 시각: %s\n", measurement_time(reading->collected_at, timestamp));
    report_storage(reading->drives);
}

static void show(const Snapshot *snapshot, char choice)
{
    report_time(snapshot);
    if (choice == '1') {
        report_summary(snapshot);
        report_storage(snapshot->drives);
    }
    if (choice == '2') {
        report_memory(snapshot);
        report_processes(snapshot);
        report_cpu(snapshot);
    }
    if (choice == '1')
        report_advice(snapshot);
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

static void browse_programs(const Snapshot *snapshot)
{
    char query[128];
    puts("\n설치 프로그램 탐색 · 정보 조회만 지원");
    for (;;) {
        puts("이름 또는 제작사로 검색 (Enter. 전체 · 0. 돌아가기)");
        fputs("검색: ", stdout);
        fflush(stdout);
        int status = read_line(query, sizeof(query));
        if (!status || (status == 1 && !strcmp(query, "0")))
            return;
        if (status < 0)
            puts("검색어를 더 짧게 입력하세요.");
        else if (show_programs(snapshot, query) < 0)
            puts("설치 프로그램 등록 정보를 읽지 못했습니다.");
    }
}

static uint32_t pid_from_input(const char *input)
{
    if (!*input || strspn(input, "0123456789") != strlen(input))
        return 0;
    errno = 0;
    unsigned long pid = strtoul(input, NULL, 10);
    return !errno && pid <= UINT32_MAX ? (uint32_t)pid : 0;
}

static const ProcessInfo *process_by_pid(const Snapshot *snapshot, uint32_t pid)
{
    if (pid) {
        for (size_t i = 0; i < snapshot->process_count; ++i)
            if (snapshot->processes[i].pid == pid)
                return &snapshot->processes[i];
    }
    return NULL;
}

static void inspect_processes(Snapshot *snapshot, int *have_snapshot, StorageReading *storage)
{
    char input[64];
    puts("\nCPU / RAM 상세 · 정보 조회만 지원");
    if (*have_snapshot)
        show(snapshot, '2');
    for (;;) {
        puts("주의사항을 볼 PID · R. 다시 측정 · 0 또는 Enter. 돌아가기");
        fputs("선택: ", stdout);
        fflush(stdout);
        int status = read_line(input, sizeof(input));
        if (!status || (status == 1 && (!*input || !strcmp(input, "0"))))
            return;
        if (status == 1 && (!strcmp(input, "R") || !strcmp(input, "r"))) {
            *have_snapshot = refresh(snapshot, storage);
            if (*have_snapshot)
                show(snapshot, '2');
            continue;
        }
        const ProcessInfo *process = status == 1 ? process_by_pid(snapshot, pid_from_input(input)) : NULL;
        if (!process) {
            puts("최근 조회 목록에 없는 PID입니다.");
            continue;
        }
        printf("%s · %s\n%s\n%s\n", process->name, process_description(process->name),
               process_category(process), process_caution(process->name));
        if (app_is_candidate(process))
            puts("앱을 닫으려면 메뉴 1에서 E를 선택하세요.");
    }
}

static char preferred_app_order(const Snapshot *snapshot)
{
    LoadState cpu = diagnose_cpu(snapshot);
    return cpu == LOAD_HIGH_ALL || cpu == LOAD_HIGH_SOME ? 'C' : 'R';
}

static bool scan_candidates(FileScan *scan)
{
    puts("Windows 기본 다운로드 폴더를 읽기 전용으로 확인합니다.");
    fflush(stdout);
    if (scan_downloads(scan) == 0)
        return true;
    puts("다운로드 폴더 검사 실패 · 다시 검사한 뒤 선택할 수 있습니다.");
    return false;
}

static void task_manager_targets(const Snapshot *snapshot)
{
    if (snapshot->processes_ok) {
        const ProcessInfo *first = &snapshot->processes[0];
        printf("메모리 목록의 첫 항목: %s (PID %" PRIu32 ")\n", first->name, first->pid);
        printf("  %s · %s\n", process_category(first), process_description(first->name));
    }
    const ProcessInfo *ranked[PROCESS_LIMIT];
    if (top_cpu_processes(snapshot, ranked)) {
        const ProcessInfo *first = ranked[0];
        printf("CPU 목록의 첫 항목: %s (PID %" PRIu32 ")\n", first->name, first->pid);
        printf("  %s · %s\n", process_category(first), process_description(first->name));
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

static void print_comparison(const Snapshot *snapshot, const Comparison *comparison,
                             const char *heading)
{
    char text[COMPARISON_BUFFER_SIZE];
    Measurement current = measurement_from(snapshot);
    int length = format_comparison(text, sizeof(text), comparison, &current);
    printf("\n%s\n", heading);
    if (length >= 0 && (size_t)length < sizeof(text))
        fputs(text, stdout);
    else
        puts("비교 결과를 표시하지 못했습니다.");
}

static RecycleSummary recycle_selected(const FileScan *scan, const FileSelection *selection)
{
    RecycleSummary result = {.selected_bytes = selection->bytes};
    for (size_t i = 0; i < scan->count; ++i) {
        if (!selection->included[i])
            continue;
        const FileCandidate *item = &scan->items[i];
        if (recycle_candidate(scan, i) == 0) {
            ++result.succeeded;
            result.recycled_bytes += item->bytes;
            printf("성공 · 파일을 휴지통으로 이동했습니다\n  %s\n", item->name);
        } else {
            ++result.failed;
            printf("실패/미확인 · 휴지통 이동을 확인하지 못했습니다\n  %s\n", item->name);
        }
    }
    return result;
}

static void browse_files(Snapshot *snapshot, int *have_snapshot, Comparison *comparison,
                         StorageReading *storage)
{
    FileScan scan = {0};
    Comparison session = {.action_attempted = true, .action = ACTION_RECYCLE_FILE};
    bool rescan = true;
    char input[256];
    for (;;) {
        if (rescan) {
            scan.count = 0;
            if (scan_candidates(&scan))
                print_candidates(&scan);
            rescan = false;
        }
        puts("\n0. 돌아가기 · R. 후보 다시 검사");
        if (scan.count)
            puts("파일 번호 또는 범위 (예: 1,3,5 / 1-3,7)");
        fputs("선택: ", stdout);
        fflush(stdout);
        int status = read_line(input, sizeof(input));
        if (!status || (status == 1 && !strcmp(input, "0")))
            return;
        if (status == 1 && (!strcmp(input, "R") || !strcmp(input, "r"))) {
            rescan = true;
            continue;
        }
        FileSelection selection;
        SelectionResult parsed = status == 1 ? select_files(input, &scan, &selection) : FILE_SELECTION_INVALID;
        if (parsed == FILE_SELECTION_EMPTY) {
            puts("파일 선택을 취소했습니다.");
            continue;
        }
        if (parsed == FILE_SELECTION_INVALID) {
            puts("표시된 파일 번호와 오름차순 범위를 입력하세요. 예: 1-3,7");
            continue;
        }
        if (UINT64_MAX - session.recycle.selected_bytes < selection.bytes ||
            SIZE_MAX - session.recycle.succeeded - session.recycle.failed < selection.count) {
            puts("이번 세션의 합계 표시 한도에 도달했습니다. 돌아간 뒤 다시 선택하세요.");
            continue;
        }
        print_selected_files(&scan, &selection);
        puts("승인 전에 RAM·CPU·저장공간 기준값을 측정합니다.");
        Snapshot before = {0};
        if (!refresh(&before, storage)) {
            puts("기준값을 측정하지 못했습니다. 다시 선택해 주세요.");
            continue;
        }
        Measurement baseline = measurement_from(&before);
        snapshot_free(&before);
        puts("휴지통으로 이동하려면 RECYCLE을 입력하세요.");
        fputs("승인 (Enter. 이번 작업 취소): ", stdout);
        fflush(stdout);
        status = read_line(input, sizeof(input));
        if (status != 1 || strcmp(input, "RECYCLE")) {
            puts("파일 정리를 취소했습니다.");
            if (!status)
                return;
            continue;
        }

        RecycleSummary result = recycle_selected(&scan, &selection);
        *comparison = (Comparison){
            .before = baseline, .baseline_set = true, .after_attempted = true,
            .action_attempted = true, .action = ACTION_RECYCLE_FILE, .recycle = result
        };
        bool first_batch = !session.baseline_set;
        if (first_batch) {
            session.before = baseline;
            session.baseline_set = true;
            session.after_attempted = true;
        }
        session.recycle.succeeded += result.succeeded;
        session.recycle.failed += result.failed;
        session.recycle.selected_bytes += result.selected_bytes;
        session.recycle.recycled_bytes += result.recycled_bytes;
        puts("작업 이후 상태를 다시 측정합니다.");
        *have_snapshot = refresh(snapshot, storage);
        print_comparison(snapshot, comparison, "직전 작업 전후 비교");
        if (first_batch)
            puts("\n이번 정리 세션 전체의 변화는 첫 작업의 전후 비교와 같습니다.");
        else
            print_comparison(snapshot, &session, "이번 정리 세션 전체의 변화 (첫 승인 기준부터)");
        rescan = true;
    }
}

static void browse_storage(StorageReading *reading, Snapshot *snapshot, int *have_snapshot,
                           Comparison *comparison)
{
    show_latest_storage(reading);
    char input[64];
    for (;;) {
        puts("\nD. 파일 후보 조회만 · R. 파일 정리");
        fputs("0 또는 Enter. 돌아가기\n선택: ", stdout);
        fflush(stdout);
        int status = read_line(input, sizeof(input));
        if (!status || (status == 1 && (!*input || !strcmp(input, "0"))))
            return;
        if (status == 1 && (!strcmp(input, "D") || !strcmp(input, "d"))) {
            FileScan scan = {0};
            if (scan_candidates(&scan))
                print_candidates(&scan);
        } else if (status == 1 && (!strcmp(input, "R") || !strcmp(input, "r"))) {
            browse_files(snapshot, have_snapshot, comparison, reading);
            return;
        } else {
            puts("D, R 또는 0을 입력하세요.");
        }
    }
}

static size_t list_app_candidates(const Snapshot *snapshot, const ProcessInfo *candidates[PROCESS_LIMIT])
{
    size_t displayed = 0;
    const ProcessInfo *by_cpu[PROCESS_LIMIT];
    if (preferred_app_order(snapshot) == 'C') {
        size_t count = top_cpu_processes(snapshot, by_cpu);
        for (size_t i = 0; i < count; ++i)
            if (app_is_candidate(by_cpu[i]))
                candidates[displayed++] = by_cpu[i];
    }
    for (size_t i = 0; i < snapshot->process_count && displayed < PROCESS_LIMIT; ++i) {
        const ProcessInfo *app = &snapshot->processes[i];
        if (!app_is_candidate(app))
            continue;
        size_t n = 0;
        while (n < displayed && candidates[n] != app)
            ++n;
        if (n == displayed)
            candidates[displayed++] = app;
    }
    return displayed;
}

static void browse_apps(Snapshot *snapshot, int *have_snapshot, Comparison *comparison,
                        StorageReading *storage)
{
    char input[64];
    puts("\n지원 앱 정상 종료 요청");
    puts("Windows에서 현재 사용자·창·제작사를 확인한 뒤 요청합니다.");
    puts("저장하지 않은 작업이 손실될 수 있습니다.");
    *have_snapshot = refresh(snapshot, storage);

    for (;;) {
        const ProcessInfo *candidates[PROCESS_LIMIT];
        size_t count = list_app_candidates(snapshot, candidates);
        puts("\n최신 앱 후보 · 사용자 확인 후 종료 검토");
        for (size_t i = 0; i < count; ++i) {
            const ProcessInfo *app = candidates[i];
            printf("  PID %" PRIu32 " · %s · RAM %.2f MiB", app->pid, app->name,
                   app->working_set / 1048576.0);
            if (app->cpu_ok)
                printf(" · CPU %.2f%%", app->cpu_percent);
            printf("\n    %s\n", process_description(app->name));
        }
        if (!count)
            puts("이 목록에 지원 앱 후보가 없습니다.");
        puts("앱 PID · R. 다시 조회 · 0. 돌아가기");
        fputs("선택: ", stdout);
        fflush(stdout);
        int status = read_line(input, sizeof(input));
        if (!status || (status == 1 && !strcmp(input, "0")))
            return;
        if (status == 1 && (!strcmp(input, "R") || !strcmp(input, "r"))) {
            *have_snapshot = refresh(snapshot, storage);
            continue;
        }
        if (status == 1 && !*input) {
            puts("앱 선택을 취소했습니다.");
            continue;
        }
        uint32_t pid = status == 1 ? pid_from_input(input) : 0;
        const ProcessInfo *selected = NULL;
        for (size_t i = 0; i < count; ++i)
            if (candidates[i]->pid == pid)
                selected = candidates[i];
        if (!selected) {
            const ProcessInfo *process = process_by_pid(snapshot, pid);
            if (process)
                printf("%s · %s\n%s\n", process->name, process_category(process),
                       process_caution(process->name));
            puts("표시된 PID만 선택할 수 있습니다.");
            continue;
        }
        ProcessInfo app = *selected;
        printf("%s (PID %" PRIu32 ") · %s\n%s\n", app.name, app.pid,
               process_description(app.name), process_caution(app.name));
        puts("창 닫기를 요청하려면 CLOSE를 입력하세요.");
        fputs("승인 (Enter. 이번 작업 취소): ", stdout);
        fflush(stdout);
        status = read_line(input, sizeof(input));
        if (status != 1 || strcmp(input, "CLOSE")) {
            puts("앱 종료 요청을 취소했습니다.");
            if (!status)
                return;
            continue;
        }

        puts("조치 직전의 상태와 앱 식별 정보를 확인합니다.");
        *have_snapshot = refresh(snapshot, storage);
        const ProcessInfo *current = process_by_pid(snapshot, app.pid);
        if (!current || current->started_ticks != app.started_ticks || strcmp(current->name, app.name)) {
            puts("앱 식별 정보가 바뀌었거나 읽을 수 없습니다. 최신 목록에서 다시 선택하세요.");
            continue;
        }
        *comparison = (Comparison){
            .before = measurement_from(snapshot), .baseline_set = true,
            .action = ACTION_CLOSE_APP, .action_attempted = true, .after_attempted = true
        };
        AppCloseResult result = close_user_app(current);
        comparison->action_success = result == APP_EXITED;
        comparison->action_pending = result == APP_REQUESTED;
        puts(result == APP_EXITED ? "앱이 정상 종료됐습니다." :
             result == APP_REQUESTED ? "창 닫기를 요청했지만 아직 종료되지 않았습니다." :
             "창 닫기 요청을 거부했거나 보내지 못했습니다.");
        puts("작업 이후 상태를 다시 측정합니다.");
        *have_snapshot = refresh(snapshot, storage);
        print_comparison(snapshot, comparison, "전후 비교");
    }
}

static void run_guided_action(Snapshot *snapshot, int *have_snapshot, Comparison *comparison,
                              StorageReading *storage)
{
    puts("\n어떤 항목을 살펴볼까요?"
         "\n  D. 다운로드 파일 확인 및 휴지통 이동"
         "\n  E. 지원 앱 확인 및 정상 종료 요청"
         "\n  P. 설치 프로그램 정보 조회"
         "\n  A. Windows 시작 프로그램 설정 열기"
         "\n  F. 현재 사용자 시작 항목 읽기"
         "\n  B. Windows 작업 관리자 열기"
         "\n  C. 전용 테스트 프로세스 종료 시연"
         "\n  0 또는 Enter. 메인 메뉴로");
    fputs("선택: ", stdout);
    fflush(stdout);
    char input[64];
    int status = read_line(input, sizeof(input));
    if (!status || (status == 1 && !*input))
        return;
    int choice = status == 1 && !input[1] ? toupper((unsigned char)input[0]) : '?';
    switch (choice) {
    case '0':
        return;
    case 'D':
        browse_files(snapshot, have_snapshot, comparison, storage);
        return;
    case 'E':
        browse_apps(snapshot, have_snapshot, comparison, storage);
        return;
    case 'P':
        browse_programs(snapshot);
        return;
    case 'A':
        perform_action(ACTION_STARTUP_SETTINGS, snapshot);
        return;
    case 'B':
        perform_action(ACTION_TASK_MANAGER, snapshot);
        return;
    case 'F':
        puts("현재 사용자 시작 폴더 및 Run 등록 이름 · 정보 조회만 지원");
        if (report_user_startup() < 0)
            puts("시작 항목을 조회하지 못했습니다.");
        puts("역할과 사용 여부를 확인하세요. 활성 상태는 Windows 시작 프로그램 설정에서 확인할 수 있습니다.");
        return;
    case 'C':
        puts("30초 뒤 자체 종료되는 전용 PowerShell 테스트를 새로 실행하고 즉시 강제 종료합니다.");
        puts("강제 종료는 저장 기회를 주지 않는 조치입니다. 이 시연의 대상에는 사용자 작업이 없습니다.");
        fputs("실행하려면 TEST를 입력하세요 (기본값은 취소): ", stdout);
        fflush(stdout);
        if (read_line(input, sizeof(input)) != 1 || strcmp(input, "TEST")) {
            puts("테스트 조치를 취소했습니다.");
            return;
        }
        break;
    default:
        puts("표시된 개선 작업을 선택하세요.");
        return;
    }

    puts("조치 직전의 RAM·CPU·저장공간을 측정합니다.");
    *have_snapshot = refresh(snapshot, storage);
    *comparison = (Comparison){
        .before = measurement_from(snapshot), .baseline_set = true,
        .action_attempted = true, .action = ACTION_TEST_PROCESS
    };
    comparison->action_success = perform_action(ACTION_TEST_PROCESS, snapshot);
    puts("작업 이후 상태를 다시 측정합니다.");
    *have_snapshot = refresh(snapshot, storage);
    comparison->after_attempted = true;
    print_comparison(snapshot, comparison, "전후 비교");
}

static void recommend(const Snapshot *snapshot)
{
    bool low_disk = false;
    for (size_t i = 0; i < DRIVE_COUNT; ++i)
        low_disk |= diagnose_drive(&snapshot->drives[i]) == LOAD_HIGH_ALL;
    if (low_disk)
        puts("추천 D · 용량이 부족한 드라이브를 확인하세요. 파일 후보는 기본 다운로드 폴더에서 찾아볼 수 있습니다.");
    LoadState cpu = diagnose_cpu(snapshot);
    bool app_relevant = diagnose_memory(snapshot) == LOAD_HIGH_ALL ||
                        cpu == LOAD_HIGH_ALL || cpu == LOAD_HIGH_SOME;
    if (app_relevant) {
        char resource = preferred_app_order(snapshot);
        const ProcessInfo *by_cpu[PROCESS_LIMIT];
        size_t count = resource == 'C' ? top_cpu_processes(snapshot, by_cpu) : snapshot->process_count;
        for (size_t i = 0; i < count && i < PROCESS_LIMIT; ++i) {
            const ProcessInfo *app = resource == 'C' ? by_cpu[i] : &snapshot->processes[i];
            if (app_is_candidate(app)) {
                printf("추천 E · %s (PID %" PRIu32 ")에서 진행 중인 작업이 있는지 확인하세요.\n",
                       app->name, app->pid);
                return;
            }
        }
        puts("추천 B · 작업 관리자에서 사용량 상위 항목과 현재 작업을 확인하세요.");
    } else if (!low_disk) {
        puts("선택 점검 · 원한다면 다운로드 파일(D)이나 설치 프로그램(P)을 확인할 수 있습니다.");
    }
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
        puts(status == 0 ? "전용 더미 파일 3개 검증 통과 (2개 이동, 변경된 1개 차단 후 다시 확인해 이동)" :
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
        if (refresh(&snapshot, NULL)) {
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
        fprintf(stderr, "사용법: %s [--once | --scan-downloads | --test-recycle-dummy | --test-close-dummy]\n", argv[0]);
        return 2;
    }

    char input[64];
    int have_snapshot = 0;
    Comparison comparison = {0};
    StorageReading storage = {0};
    for (;;) {
        fputs("\n0. 종료\n1. 내 PC 진단 및 개선\n2. CPU / RAM 자세히 보기\n"
              "3. 설치 프로그램 살펴보기\n4. 파일 및 저장공간 살펴보기\n"
              "5. 이전 진단과 비교하기\n6. 진단 보고서 저장\n선택: ", stdout);
        fflush(stdout);
        int line_status = read_line(input, sizeof(input));
        if (!line_status)
            break;
        if (line_status < 0 || input[0] < '0' || input[0] > '6' || input[1] != '\0') {
            puts("표시된 메뉴 번호를 입력하세요.");
            continue;
        }
        char choice = input[0];
        if (choice == '0')
            break;

        if (choice == '5') {
            if (!comparison.baseline_set && !have_snapshot) {
                have_snapshot = refresh(&snapshot, &storage);
                if (!have_snapshot)
                    continue;
            }
            if (have_snapshot && (!comparison.baseline_set ||
                (!comparison.action_attempted && comparison.after_attempted))) {
                comparison.before = measurement_from(&snapshot);
                comparison.baseline_set = true;
            }
            have_snapshot = refresh(&snapshot, &storage);
            comparison.after_attempted = true;
            print_comparison(&snapshot, &comparison, comparison.action_attempted ?
                             "직전 작업 기준과 최신 측정 비교" : "전후 비교");
            continue;
        }
        if (choice == '1' || (!have_snapshot && choice != '4')) {
            if (choice == '1' && have_snapshot && !comparison.action_attempted)
                comparison = (Comparison){.before = measurement_from(&snapshot), .baseline_set = true};
            have_snapshot = refresh(&snapshot, &storage);
            comparison.after_attempted = comparison.baseline_set;
        }
        switch (choice) {
        case '1':
            if (have_snapshot) {
                show(&snapshot, '1');
                recommend(&snapshot);
            } else {
                puts("확인 필요 · Windows 측정값을 가져오지 못했습니다.");
            }
            run_guided_action(&snapshot, &have_snapshot, &comparison, &storage);
            break;
        case '2':
            inspect_processes(&snapshot, &have_snapshot, &storage);
            break;
        case '3':
            browse_programs(&snapshot);
            break;
        case '4':
            browse_storage(&storage, &snapshot, &have_snapshot, &comparison);
            break;
        case '6':
            if (have_snapshot)
                save_current_report(&snapshot, &comparison);
            else
                puts("저장할 진단 결과가 없습니다.");
            break;
        }
    }
    snapshot_free(&snapshot);
    return ferror(stdin) ? 1 : 0;
}
