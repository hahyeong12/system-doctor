#include "diagnosis.h"

#include <strings.h>

LoadState diagnose_memory(const Snapshot *snapshot)
{
    if (!snapshot->memory_ok)
        return LOAD_UNKNOWN;
    if (snapshot_usage(snapshot) >= RAM_HIGH_PERCENT ||
        snapshot->available_kib < RAM_LOW_AVAILABLE_KIB)
        return LOAD_HIGH_ALL;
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

const char *process_description(const char *name)
{
    static const struct {
        const char *name;
        const char *description;
    } known[] = {
        {"vmmemWSL", "WSL Linux 가상 환경"},
        {"chrome", "Google Chrome 웹 브라우저"},
        {"Code", "Visual Studio Code 편집기"},
        {"mysqld", "MySQL 데이터베이스 서버"},
        {"msedge", "Microsoft Edge 웹 브라우저"},
        {"firefox", "Firefox 웹 브라우저"},
        {"explorer", "Windows 파일 탐색기 및 바탕 화면"},
        {"powershell", "Windows PowerShell 명령 실행 환경"}
    };

    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
        if (strcasecmp(name, known[i].name) == 0)
            return known[i].description;
    return "알 수 없는 프로그램";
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
