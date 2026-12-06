#define _POSIX_C_SOURCE 200809L
#include "runner.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define OUTPUT_LIMIT (8U * 1024U * 1024U)
#define ERROR_LIMIT 16384U

void command_result_free(CommandResult *result)
{
    free(result->out);
    free(result->err);
    memset(result, 0, sizeof(*result));
}

static void child_fail(void)
{
    static const char message[] = "System Doctor: child setup or execvp failed.\n";
    ssize_t written = write(STDERR_FILENO, message, sizeof(message) - 1);
    (void)written;
    _exit(127);
}

static int run_command(char *const argv[], int supplied_input, CommandResult *result,
                       char *error, size_t error_size)
{
    int output[2], diagnostic[2];
    memset(result, 0, sizeof(*result));
    result->out = malloc(OUTPUT_LIMIT + 1);
    result->err = malloc(ERROR_LIMIT + 1);
    if (!result->out || !result->err) {
        snprintf(error, error_size, "출력 버퍼 메모리 할당 실패");
        command_result_free(result);
        return -1;
    }
    result->out[0] = result->err[0] = '\0';
    if (pipe(output) < 0) {
        snprintf(error, error_size, "pipe 실패: %s", strerror(errno));
        command_result_free(result);
        return -1;
    }
    if (pipe(diagnostic) < 0) {
        snprintf(error, error_size, "pipe 실패: %s", strerror(errno));
        close(output[0]); close(output[1]);
        command_result_free(result);
        return -1;
    }
    pid_t child = fork();
    if (child < 0) {
        snprintf(error, error_size, "fork 실패: %s", strerror(errno));
        close(output[0]); close(output[1]);
        close(diagnostic[0]); close(diagnostic[1]);
        command_result_free(result);
        return -1;
    }
    if (child == 0) {
        close(output[0]); close(diagnostic[0]);
        /* Protect the menu input from being consumed by PowerShell. */
        int input = supplied_input >= 0 ? supplied_input : open("/dev/null", O_RDONLY);
        if (input < 0) child_fail();
        if (dup2(diagnostic[1], STDERR_FILENO) < 0) child_fail();
        if (dup2(output[1], STDOUT_FILENO) < 0 ||
            dup2(input, STDIN_FILENO) < 0) child_fail();
        if (input > STDERR_FILENO) close(input);
        if (output[1] > STDERR_FILENO) close(output[1]);
        if (diagnostic[1] > STDERR_FILENO) close(diagnostic[1]);
        execvp(argv[0], argv);
        child_fail();
    }
    close(output[1]); close(diagnostic[1]);
    struct pollfd streams[2] = {
        {output[0], POLLIN, 0}, {diagnostic[0], POLLIN, 0}
    };
    size_t lengths[2] = {0, 0};
    const size_t limits[2] = {OUTPUT_LIMIT, ERROR_LIMIT};
    char *buffers[2] = {result->out, result->err};
    int active = 2, failed = 0;
    while (active > 0) {
        int ready;
        do { ready = poll(streams, 2, -1); } while (ready < 0 && errno == EINTR);
        if (ready < 0) {
            failed = 1;
            break;
        }
        for (size_t i = 0; i < 2; ++i) {
            if (streams[i].fd < 0 || !streams[i].revents) continue;
            char chunk[4096];
            ssize_t n;
            do { n = read(streams[i].fd, chunk, sizeof(chunk)); }
            while (n < 0 && errno == EINTR);
            if (n <= 0) {
                if (n < 0) failed = 1;
                close(streams[i].fd);
                streams[i].fd = -1;
                --active;
            } else {
                size_t available = limits[i] - lengths[i];
                size_t count = (size_t)n < available ? (size_t)n : available;
                memcpy(buffers[i] + lengths[i], chunk, count);
                lengths[i] += count;
                buffers[i][lengths[i]] = '\0';
                /* Continue draining to avoid blocking the child on a full pipe. */
                if ((size_t)n > available) failed = 1;
                if (memchr(chunk, '\0', (size_t)n)) failed = 1;
            }
        }
    }
    for (size_t i = 0; i < 2; ++i)
        if (streams[i].fd >= 0) close(streams[i].fd);
    int status = 0;
    pid_t waited;
    do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited < 0 || failed) {
        snprintf(error, error_size,
                 "자식 출력 읽기/waitpid 실패 또는 출력 제한(8 MiB/16 KiB) 초과");
        command_result_free(result);
        return -1;
    }
    result->signaled = WIFSIGNALED(status);
    result->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return 0;
}

int command_run(char *const argv[], CommandResult *result,
                char *error, size_t error_size)
{
    return run_command(argv, -1, result, error, error_size);
}

int powershell_run_input(const char *script, const char *data, CommandResult *result,
                         char *error, size_t error_size)
{
    char *argv[] = {"powershell.exe", "-NoLogo", "-NoProfile", "-STA",
                    "-NonInteractive", "-InputFormat", "Text",
                    "-OutputFormat", "Text", "-Command", (char *)script, NULL};
    if (!data)
        return command_run(argv, result, error, error_size);

    FILE *input = tmpfile();
    if (!input || fputs(data, input) == EOF || fflush(input) == EOF ||
        fseek(input, 0, SEEK_SET) < 0) {
        snprintf(error, error_size, "PowerShell 입력 준비 실패: %s", strerror(errno));
        if (input)
            fclose(input);
        return -1;
    }
    int status = run_command(argv, fileno(input), result, error, error_size);
    fclose(input);
    return status;
}

int powershell_run(const char *script, CommandResult *result,
                   char *error, size_t error_size)
{
    return powershell_run_input(script, NULL, result, error, error_size);
}
