#include "diagnosis.h"

#include <strings.h>

LoadState diagnose_drive(const DriveInfo *drive)
{
    if (!drive->total_bytes)
        return LOAD_UNKNOWN;
    if (drive->free_bytes < DISK_LOW_BYTES ||
        100.0 * drive->free_bytes / drive->total_bytes < DISK_LOW_PERCENT)
        return LOAD_HIGH_ALL;
    return LOAD_NORMAL;
}

LoadState diagnose_memory(const Snapshot *snapshot)
{
    if (!snapshot->memory_ok)
        return LOAD_UNKNOWN;
    double usage = snapshot_usage(snapshot);
    if (usage >= RAM_HIGH_PERCENT || snapshot->available_kib < RAM_LOW_AVAILABLE_KIB)
        return LOAD_HIGH_ALL;
    if (usage >= RAM_INTEREST_PERCENT || snapshot->available_kib < RAM_INTEREST_AVAILABLE_KIB)
        return LOAD_LIMITED;
    return LOAD_NORMAL;
}

LoadState diagnose_cpu(const Snapshot *snapshot)
{
    if (snapshot->cpu_count != CPU_SAMPLE_COUNT)
        return LOAD_UNKNOWN;

    size_t high = 0;
    for (size_t i = 0; i < snapshot->cpu_count; ++i) {
        if (snapshot->cpu_samples[i] >= CPU_HIGH_PERCENT)
            ++high;
    }
    if (high == CPU_SAMPLE_COUNT)
        return LOAD_HIGH_ALL;
    return high ? LOAD_HIGH_SOME : LOAD_NORMAL;
}

typedef enum { PROTECTED, CLOSE_SUPPORTED, INFORMATION_ONLY } ProcessRole;

typedef struct {
    const char *name;
    const char *description;
    const char *caution;
    ProcessRole role;
} Program;

static const Program *find_program(const char *name)
{
    static const Program known[] = {
        {"vmmemWSL", "WSL Linux 가상 환경", "빌드, 터미널, 컨테이너 등 WSL 작업이 영향을 받으므로 종료하지 마세요.", PROTECTED},
        {"Memory Compression", "Windows 메모리 압축 기능", "Windows가 RAM을 관리하는 데 사용합니다. 종료하지 마세요.", PROTECTED},
        {"chrome", "Google Chrome 웹 브라우저", "열린 탭, 양식, 다운로드를 확인하고 작업을 저장한 뒤 종료를 검토하세요.", CLOSE_SUPPORTED},
        {"Code", "Visual Studio Code 편집기", "편집한 파일을 저장하고 빌드와 터미널 작업을 확인하세요.", CLOSE_SUPPORTED},
        {"mysqld", "MySQL 데이터베이스 서버", "연결 중인 앱이나 사용자가 있을 수 있습니다. 서비스를 종료하지 마세요.", PROTECTED},
        {"msedge", "Microsoft Edge 웹 브라우저", "열린 탭, 양식, 다운로드를 확인하고 작업을 저장한 뒤 종료를 검토하세요.", CLOSE_SUPPORTED},
        {"firefox", "Firefox 웹 브라우저", "열린 탭, 양식, 다운로드를 확인하고 작업을 저장한 뒤 종료를 검토하세요.", CLOSE_SUPPORTED},
        {"explorer", "Windows 파일 탐색기 및 바탕 화면", "바탕 화면과 작업 표시줄에 영향을 줄 수 있습니다. 이 항목을 종료하지 마세요.", PROTECTED},
        {"powershell", "Windows PowerShell 명령 실행 환경", "진행 중인 명령과 연결된 작업이 있는지 확인하세요.", INFORMATION_ONLY},
        {"MsMpEng", "Windows 보안 · Microsoft Defender", "보안 검사에 쓰입니다. 종료하거나 보호 기능을 끄지 마세요.", PROTECTED},
        {"NisSrv", "Microsoft Defender 네트워크 검사", "Windows 보안 기능입니다. 이 항목을 종료하지 마세요.", PROTECTED},
        {"SecurityHealthService", "Windows 보안 상태 서비스", "보안 상태 확인에 쓰입니다. 이 서비스를 종료하지 마세요.", PROTECTED},
        {"svchost", "Windows 서비스 호스트", "여러 Windows 기능이 영향을 받을 수 있습니다. 이 항목을 종료하지 마세요.", PROTECTED},
        {"services", "Windows 서비스 관리 프로세스", "Windows 서비스 관리에 쓰입니다. 이 항목을 종료하지 마세요.", PROTECTED},
        {"System", "Windows 시스템 프로세스", "운영체제가 사용하는 항목입니다. 이 항목을 종료하지 마세요.", PROTECTED}
    };

    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
        if (strcasecmp(name, known[i].name) == 0)
            return &known[i];
    return NULL;
}

const char *process_description(const char *name)
{
    const Program *program = find_program(name);
    return program ? program->description : "알 수 없는 프로그램";
}

const char *process_caution(const char *name)
{
    const Program *program = find_program(name);
    return program ? program->caution : "역할과 현재 사용 여부를 확인할 때까지 그대로 두세요.";
}

bool app_is_candidate(const ProcessInfo *process)
{
    const Program *program = find_program(process->name);
    return program && program->role == CLOSE_SUPPORTED && process->pid && process->started_ticks;
}

const char *process_category(const ProcessInfo *process)
{
    const Program *program = find_program(process->name);
    if (!program)
        return "확인 필요 · 정보 조회만 지원";
    if (program->role == PROTECTED)
        return "보호 대상 · 종료 금지";
    if (app_is_candidate(process))
        return "사용자 확인 후 종료 검토";
    return program->role == CLOSE_SUPPORTED ? "시작 시각 확인 필요 · 정보 조회만 지원" :
                                              "정보 조회만 지원";
}

size_t top_cpu_processes(const Snapshot *snapshot,
                         const ProcessInfo *ranked[PROCESS_LIMIT])
{
    size_t count = 0;
    if (!snapshot->processes_ok)
        return 0;
    for (size_t i = 0; i < snapshot->process_count; ++i) {
        const ProcessInfo *process = &snapshot->processes[i];
        if (!process->cpu_ok)
            continue;
        size_t pos = 0;
        while (pos < count &&
               (ranked[pos]->cpu_percent > process->cpu_percent ||
                (ranked[pos]->cpu_percent == process->cpu_percent &&
                 ranked[pos]->pid < process->pid)))
            ++pos;
        if (pos == PROCESS_LIMIT)
            continue;
        if (count < PROCESS_LIMIT)
            ++count;
        for (size_t j = count - 1; j > pos; --j)
            ranked[j] = ranked[j - 1];
        ranked[pos] = process;
    }
    return count;
}
