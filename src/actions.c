#include "actions.h"
#include "runner.h"

#include <errno.h>
#include <inttypes.h>
#include <string.h>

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
