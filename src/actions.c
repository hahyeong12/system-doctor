#include "actions.h"
#include "runner.h"

#include <errno.h>
#include <inttypes.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>

static const char startup_script[] =
    "$ErrorActionPreference='Stop';"
    "Start-Process -FilePath 'ms-settings:startupapps';"
    "[Console]::WriteLine('ACT|OPEN');";

static const char task_manager_script[] =
    "$ErrorActionPreference='Stop';"
    "Start-Process -FilePath (Join-Path ([Environment]::SystemDirectory) 'Taskmgr.exe');"
    "[Console]::WriteLine('ACT|OPEN');";

/*
 * Start directly so Process retains the creation handle. The fresh PID lookup
 * is only a check: Kill is invoked on the original Process, never the lookup.
 * The child exits on its own even if this script fails before Kill.
 */
static const char test_script[] =
    "$ErrorActionPreference='Stop';"
    "$info=New-Object System.Diagnostics.ProcessStartInfo;"
    "$info.FileName=Join-Path $PSHOME 'powershell.exe';"
    "$info.Arguments='-NoLogo -NoProfile -NonInteractive -Command Start-Sleep -Seconds 30';"
    "$info.UseShellExecute=$false;"
    "$info.CreateNoWindow=$true;"
    "$info.RedirectStandardInput=$true;"
    "$info.RedirectStandardOutput=$true;"
    "$info.RedirectStandardError=$true;"
    "$child=$null; $check=$null;"
    "try {"
      "$child=[System.Diagnostics.Process]::Start($info);"
      "$child.StandardInput.Close();"
      "$ownedHandle=$child.SafeHandle;"
      "if ($ownedHandle.IsInvalid -or $ownedHandle.IsClosed) { throw 'no handle'; };"
      "$ownedId=$child.Id;"
      "$started=$child.StartTime.Ticks;"
      "$check=Get-Process -Id $ownedId -ErrorAction Stop;"
      "if ($ownedId -le 0 -or $check.Id -ne $ownedId -or "
          "$check.StartTime.Ticks -ne $started -or $child.HasExited) { throw 'identity'; };"
      "$child.Kill();"
      "if (-not $child.WaitForExit(5000)) { throw 'not confirmed'; };"
      "[Console]::WriteLine('ACT|STOP|'+$ownedId.ToString([Globalization.CultureInfo]::InvariantCulture));"
    "} catch {"
      "[Console]::WriteLine('ACT|ERROR');"
    "} finally {"
      "if ($null -ne $check) { $check.Dispose() };"
      "if ($null -ne $child) { $child.Dispose() };"
    "};";

int windows_action(WindowsAction action, uint32_t *test_pid)
{
    const char *script;
    switch (action) {
    case ACTION_STARTUP_SETTINGS: script = startup_script; break;
    case ACTION_TASK_MANAGER: script = task_manager_script; break;
    case ACTION_TEST_PROCESS: script = test_script; break;
    default: return -1;
    }

    CommandResult result;
    char error[256];
    if (powershell_run(script, &result, error, sizeof(error)) < 0)
        return -1;

    int status = -1;
    if (!result.signaled && result.exit_code == 0) {
        if (action != ACTION_TEST_PROCESS) {
            if (!strcmp(result.out, "ACT|OPEN\r\n") || !strcmp(result.out, "ACT|OPEN\n"))
                status = 0;
        } else if (!strncmp(result.out, "ACT|STOP|", 9)) {
            const char *pid = result.out + 9;
            char *end;
            errno = 0;
            uintmax_t value = strtoumax(pid, &end, 10);
            if (*pid >= '1' && *pid <= '9' && !errno &&
                value <= UINT32_MAX && (!strcmp(end, "\r\n") || !strcmp(end, "\n"))) {
                *test_pid = (uint32_t)value;
                status = 0;
            }
        }
    }
    command_result_free(&result);
    return status;
}

static const char close_script[] = {
#include "close_app_script.h"
    0
};

bool app_is_candidate(const ProcessInfo *process)
{
    return process->pid && process->started_ticks &&
           (!strcasecmp(process->name, "chrome") || !strcasecmp(process->name, "msedge") ||
            !strcasecmp(process->name, "Code") || !strcasecmp(process->name, "firefox"));
}

static int close_reply(const char *input)
{
    CommandResult result;
    char error[256];
    if (powershell_run_input(close_script, input, &result, error, sizeof(error)) < 0)
        return APP_DENIED;
    int state = APP_DENIED;
    if (!result.signaled && !result.exit_code) {
        result.out[strcspn(result.out, "\r\n")] = '\0';
        if (!strcmp(result.out, "APP|EXITED"))
            state = APP_EXITED;
        else if (!strcmp(result.out, "APP|REQUESTED"))
            state = APP_REQUESTED;
        else if (!strcmp(result.out, "APP|PROBE-OK"))
            state = -1;
    }
    command_result_free(&result);
    return state;
}

AppCloseResult close_user_app(const ProcessInfo *process)
{
    if (!app_is_candidate(process))
        return APP_DENIED;
    char input[96];
    snprintf(input, sizeof(input), "CLOSE\n%" PRIu32 "\n%" PRIu64 "\n%.7s\n",
             process->pid, process->started_ticks, process->name);
    int status = close_reply(input);
    return status < 0 ? APP_DENIED : (AppCloseResult)status;
}

int close_app_probe(void)
{
    return close_reply("PROBE\n") == -1 ? 0 : -1;
}

int report_user_startup(void)
{
    static const char script[] =
        "$ErrorActionPreference='Stop';"
        "[Console]::OutputEncoding=[Text.Encoding]::UTF8;"
        "function Print-Name([string]$name) {"
          "[Console]::WriteLine(($name -replace '[\\p{C}]','?'));"
        "};"
        "try {"
          "$key=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Software\\Microsoft\\Windows\\CurrentVersion\\Run');"
          "if ($null -ne $key) {"
            "try { $key.GetValueNames() | Select-Object -First 50 | ForEach-Object { Print-Name ('Run: '+$_) } }"
            "finally { $key.Dispose() };"
          "};"
          "$folder=[Environment]::GetFolderPath('Startup');"
          "if ($folder -and [IO.Directory]::Exists($folder)) {"
            "[IO.Directory]::EnumerateFiles($folder) | Select-Object -First 50 | "
              "ForEach-Object { Print-Name ('Startup: '+[IO.Path]::GetFileName($_)) };"
          "};"
        "} catch { exit 1 };";
    CommandResult result;
    char error[256];
    if (powershell_run(script, &result, error, sizeof(error)) < 0)
        return -1;
    int status = -1;
    if (!result.signaled && !result.exit_code) {
        status = 0;
        if (result.out[0])
            printf("%s", result.out);
        else
            puts("이 범위에서 시작 항목을 찾지 못했습니다.");
    }
    command_result_free(&result);
    return status;
}
