#include "collector.h"
#include "runner.h"
#include <stdio.h>

/* ASCII-only protocol; process names are hex-encoded UTF-8. No formatting tables. */
static const char script[] =
    "$ErrorActionPreference='Stop';"
    "$ProgressPreference='SilentlyContinue';"
    "[Console]::OutputEncoding=[System.Text.Encoding]::ASCII;"
    "$inv=[System.Globalization.CultureInfo]::InvariantCulture;"
    "[Console]::WriteLine('SD1');"
    "try {"
      "$os=Get-CimInstance -ClassName Win32_OperatingSystem -ErrorAction Stop;"
      "$mem=Get-CimInstance -ClassName Win32_PerfFormattedData_PerfOS_Memory -ErrorAction Stop;"
      "if ($null -eq $os.TotalVisibleMemorySize -or "
          "$null -eq $mem.AvailableKBytes) { throw 'missing memory'; };"
      "$total=[uint64]$os.TotalVisibleMemorySize;"
      "$free=[uint64]$mem.AvailableKBytes;"
      "[Console]::WriteLine('MEM|OK|'+$total.ToString($inv)+'|'+$free.ToString($inv));"
    "} catch { [Console]::WriteLine('MEM|ERROR'); };"
    "try {"
      "$enumErrors=@();"
      "$items=@(Get-Process -ErrorAction SilentlyContinue -ErrorVariable enumErrors);"
      "$skipped=[uint64]0;"
      "foreach ($item in $items) {"
        "try {"
          "$procId=$item.Id;"
          "$name=$item.ProcessName;"
          "$ws=$item.WorkingSet64;"
          "if ($null -eq $procId -or $null -eq $ws -or $ws -lt 0 -or "
              "[string]::IsNullOrEmpty($name)) { throw 'unavailable process'; };"
          "$hex=[System.BitConverter]::ToString("
            "[System.Text.Encoding]::UTF8.GetBytes($name)).Replace('-','');"
          "[Console]::WriteLine('PROC|'+$procId.ToString($inv)+'|'+"
            "$ws.ToString($inv)+'|'+$hex);"
        "} catch { $skipped++; };"
      "};"
      "[Console]::WriteLine('PROCS|OK|'+$skipped.ToString($inv)+'|'+"
        "$enumErrors.Count.ToString($inv));"
    "} catch { [Console]::WriteLine('PROCS|ERROR'); };"
    "[Console]::WriteLine('END');";

int collect_windows(Snapshot *snapshot, char *error, size_t error_size)
{
    char *argv[] = {"powershell.exe", "-NoLogo", "-NoProfile",
                    "-NonInteractive", "-InputFormat", "Text",
                    "-OutputFormat", "Text", "-Command", (char *)script, NULL};
    CommandResult result;
    if (command_run(argv, &result, error, error_size) < 0) return -1;
    if (result.signaled || result.exit_code != 0) {
        snprintf(error, error_size,
                 "PowerShell 실행 실패(종료 코드 %d). WSL interop와 PATH를 확인하세요.",
                 result.exit_code);
        command_result_free(&result);
        return -1;
    }
    int status = snapshot_parse(result.out, snapshot, error, error_size);
    /* Never print untrusted stderr as terminal commands or accept it as data. */
    if (status == 0 && result.err[0]) {
        fprintf(stderr, "주의: PowerShell 진단 메시지가 발생했습니다. 결과는 일부 누락될 수 있습니다.\n");
    }
    command_result_free(&result);
    if (status == 0) snapshot_sort(snapshot);
    return status;
}
