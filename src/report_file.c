#define _POSIX_C_SOURCE 200809L
#include "report_file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static const char directory[] = "reports";

static int open_directory(void)
{
    if (mkdir(directory, 0700) < 0 && errno != EEXIST)
        return -1;
    int fd = open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;

    struct stat info;
    int status = fstat(fd, &info);
    int error = errno;
    if (!status && (info.st_uid != geteuid() || (info.st_mode & 0077)))
        error = EACCES;
    else if (!status)
        return fd;
    close(fd);
    errno = error;
    return -1;
}

static int write_all(int fd, const char *text, size_t remaining)
{
    while (remaining) {
        ssize_t written = write(fd, text, remaining);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0) {
            if (!written)
                errno = EIO;
            return -1;
        }
        text += written;
        remaining -= (size_t)written;
    }
    return 0;
}

static int format_report(char *text, size_t size, const Measurement *current,
                         const Comparison *comparison)
{
    char ram[256], cpu[180], timestamp[64], changes[COMPARISON_BUFFER_SIZE];
    if (current->memory_ok) {
        const double gib = 1048576.0;
        uint64_t used = current->total_kib - current->available_kib;
        snprintf(ram, sizeof(ram), "RAM: %.2f / %.2f GiB 사용 (%.1f%%), %.2f GiB 사용 가능 · %s",
                 used / gib, current->total_kib / gib, 100.0 * used / current->total_kib,
                 current->available_kib / gib, current->memory_state == LOAD_HIGH_ALL ?
                 "메모리 압박 가능성" : current->memory_state == LOAD_LIMITED ?
                 RAM_INTEREST_LABEL : "압박 기준 미해당");
    } else {
        snprintf(ram, sizeof(ram), "RAM: 측정 불가");
    }

    if (current->cpu_count == CPU_SAMPLE_COUNT) {
        const char *conclusion = "고부하 기준 미해당";
        if (current->cpu_state == LOAD_HIGH_ALL)
            conclusion = "측정 내내 높은 부하";
        if (current->cpu_state == LOAD_HIGH_SOME)
            conclusion = "일부 구간 상승";
        snprintf(cpu, sizeof(cpu), "CPU: 평균 %.1f%% · %s", current->cpu_percent, conclusion);
    } else {
        snprintf(cpu, sizeof(cpu), "CPU: 측정 불가 (유효 구간 %zu/%d)",
                 current->cpu_count, CPU_SAMPLE_COUNT);
    }

    int length = format_comparison(changes, sizeof(changes), comparison, current);
    if (length < 0 || (size_t)length >= sizeof(changes))
        return -1;
    int used = snprintf(text, size, "System Doctor 진단 보고서\n진단 시간: %s\n\n"
                        "자원 상태 및 진단 결론\n%s\n%s\n",
                        measurement_time(current->collected_at, timestamp), ram, cpu);
    bool any_drive = false;
    for (size_t i = 0; i < DRIVE_COUNT && used >= 0 && (size_t)used < size; ++i) {
        const DriveInfo *drive = &current->drives[i];
        if (!drive->total_bytes)
            continue;
        any_drive = true;
        int row = snprintf(text + used, size - (size_t)used,
                           "%c: 전체 %.2f GiB, 남음 %.2f GiB · %s\n",
                           (int)('A' + i), drive->total_bytes / 1073741824.0,
                           drive->free_bytes / 1073741824.0,
                           diagnose_drive(drive) == LOAD_HIGH_ALL ? "남은 용량 확인" : "정상 범위");
        if (row < 0)
            return -1;
        used += row;
    }
    if (used < 0 || (size_t)used >= size)
        return -1;
    int tail = snprintf(text + used, size - (size_t)used, "%s\n%s",
                        any_drive ? "" : "저장공간: 측정 불가\n", changes);
    return tail < 0 ? -1 : used + tail;
}

int save_report(const Measurement *current, const Comparison *comparison,
                char *filename, size_t filename_size)
{
    char text[COMPARISON_BUFFER_SIZE + 3300];
    int length = format_report(text, sizeof(text), current, comparison);
    if (length < 0 || (size_t)length >= sizeof(text)) {
        errno = EOVERFLOW;
        return -1;
    }

    char stamp[32];
    time_t now = time(NULL);
    struct tm utc;
    if (!gmtime_r(&now, &utc) || !strftime(stamp, sizeof(stamp), "%Y%m%dT%H%M%SZ", &utc)) {
        errno = EOVERFLOW;
        return -1;
    }

    int folder = open_directory();
    if (folder < 0)
        return -1;

    char name[96];
    int fd = -1;
    for (unsigned suffix = 0; suffix < 1000; ++suffix) {
        snprintf(name, sizeof(name), "system-doctor-%s-%03u.txt", stamp, suffix);
        int path_length = snprintf(filename, filename_size, "%s/%s", directory, name);
        if (path_length < 0 || (size_t)path_length >= filename_size) {
            errno = ENAMETOOLONG;
            break;
        }
        fd = openat(folder, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0 || errno != EEXIST)
            break;
    }

    int status = -1;
    int error = errno;
    if (fd >= 0) {
        status = write_all(fd, text, (size_t)length);
        error = errno;
        if (close(fd) < 0 && status == 0) {
            status = -1;
            error = errno;
        }
        if (status < 0)
            unlinkat(folder, name, 0);
    }
    close(folder);
    if (status < 0)
        errno = error;
    return status;
}
