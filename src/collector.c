#include "collector.h"
#include "runner.h"
#include <stdio.h>
#include <string.h>

#define STRINGIFY_VALUE(value) #value
#define STRINGIFY(value) STRINGIFY_VALUE(value)

/* ASCII-only protocol; process names are hex-encoded UTF-8. No formatting tables. */
static const char protocol_header[] =
    "$ErrorActionPreference='Stop';"
    "$ProgressPreference='SilentlyContinue';"
    "[Console]::OutputEncoding=[System.Text.Encoding]::ASCII;"
    "$inv=[System.Globalization.CultureInfo]::InvariantCulture;"
    "[Console]::WriteLine('SD1');";

static const char memory_script[] =
    "try {"
      "$os=Get-CimInstance -ClassName Win32_OperatingSystem -ErrorAction Stop;"
      "$mem=Get-CimInstance -ClassName Win32_PerfFormattedData_PerfOS_Memory -ErrorAction Stop;"
      "if ($null -eq $os.TotalVisibleMemorySize -or "
          "$null -eq $mem.AvailableKBytes) { throw 'missing memory'; };"
      "$total=[uint64]$os.TotalVisibleMemorySize;"
      "$free=[uint64]$mem.AvailableKBytes;"
      "[Console]::WriteLine('MEM|OK|'+$total.ToString($inv)+'|'+$free.ToString($inv));"
    "} catch { [Console]::WriteLine('MEM|ERROR'); };";

static const char disk_script[] =
    "try {"
      "foreach ($disk in @(Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=3')) {"
        "if ($disk.Size -gt 0 -and $null -ne $disk.FreeSpace -and "
            "$disk.FreeSpace -le $disk.Size -and $disk.DeviceID -cmatch '^[A-Z]:$') {"
          "$serial=[uint32]0;"
          "if ($disk.VolumeSerialNumber -match '^[0-9a-fA-F]{8}$') {"
            "$serial=[Convert]::ToUInt32($disk.VolumeSerialNumber,16);"
          "};"
          "[Console]::WriteLine('DISK|'+$disk.DeviceID[0]+'|'+$disk.Size.ToString($inv)+'|'+"
            "$disk.FreeSpace.ToString($inv)+'|'+$serial.ToString($inv));"
        "};"
      "};"
    "} catch {};";

static const char cpu_script[] =
    "$logical=0;"
    "try {"
      "$system=Get-CimInstance -ClassName Win32_ComputerSystem;"
      "$logical=[uint32]$system.NumberOfLogicalProcessors;"
    "} catch {};"
    "[Console]::WriteLine('LOGICAL|'+$logical.ToString($inv));"
    "$nativeCpu=$false;"
    "if ($logical -gt 0 -and $logical -le 64) {"
      "try {"
        "Add-Type -TypeDefinition 'using System.Runtime.InteropServices;"
          "public static class DoctorCpu {"
            "[DllImport(\"kernel32.dll\")] public static extern bool "
              "GetSystemTimes(out ulong idle, out ulong kernel, out ulong user);"
          "}';"
        "$nativeCpu=$true;"
      "} catch {};"
    "};"
    "function Read-TotalCpu {"
      "try {"
        "if ($nativeCpu) {"
          "$idle=[uint64]0; $kernel=[uint64]0; $user=[uint64]0;"
          "if ([DoctorCpu]::GetSystemTimes([ref]$idle,[ref]$kernel,[ref]$user)) {"
            "return [pscustomobject]@{Idle=$idle;Total=($kernel+$user)};"
          "};"
          "return;"
        "};"
        "$counter=Get-CimInstance -ClassName Win32_PerfRawData_PerfOS_Processor "
          "-Filter \"Name='_Total'\";"
        "if ($null -ne $counter.PercentProcessorTime -and "
            "$null -ne $counter.Timestamp_Sys100NS) {"
          "[pscustomobject]@{Idle=$counter.PercentProcessorTime;Total=$counter.Timestamp_Sys100NS};"
        "};"
      "} catch {};"
    "};"
    "$baseline=@{};"
    "$clock=[System.Diagnostics.Stopwatch]::StartNew();"
    "if ($logical -gt 0) {"
      "foreach ($item in @(Get-Process -ErrorAction SilentlyContinue)) {"
        "try {"
          "if ($item.Id -eq 0) { continue };"
          "$started=$item.StartTime.ToUniversalTime().Ticks;"
          "$cpu=$item.TotalProcessorTime.Ticks;"
          "$baseline[$item.Id]=@($started,$cpu,$clock.Elapsed.Ticks);"
        "} catch {};"
      "};"
    "};"
    "$previous=Read-TotalCpu;"
    "$consecutive=@();$best=@();"
    "for ($sample=0; $sample -lt (" STRINGIFY(CPU_SAMPLE_COUNT) "*2) -and "
        "$best.Count -lt " STRINGIFY(CPU_SAMPLE_COUNT) "; $sample++) {"
      "Start-Sleep -Milliseconds 1000;"
      "$current=Read-TotalCpu;"
      "$validInterval=$false;"
      "if ($null -ne $previous -and $null -ne $current -and "
          "$current.Total -gt $previous.Total -and "
          "$current.Idle -ge $previous.Idle) {"
        "$idle=$current.Idle-$previous.Idle;"
        "$elapsed=$current.Total-$previous.Total;"
        "if ($idle -le $elapsed) {"
          "$validInterval=$true;"
          "$consecutive+=('CPU|'+$idle.ToString($inv)+'|'+$elapsed.ToString($inv));"
          "if ($consecutive.Count -ge $best.Count) { $best=$consecutive; };"
        "};"
      "};"
      "if (!$validInterval) { $consecutive=@(); };"
      "$previous=$current;"
    "};"
    "foreach ($row in $best) { [Console]::WriteLine($row); };"
    "for ($sample=$best.Count; $sample -lt " STRINGIFY(CPU_SAMPLE_COUNT) "; $sample++) {"
      "[Console]::WriteLine('CPU|ERROR');"
    "};";

static const char process_script[] =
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
          "$delta=0; $duration=0; $started=0;"
          "try { $started=$item.StartTime.ToUniversalTime().Ticks; } catch {};"
          "$first=$baseline[$procId];"
          "if ($null -ne $first) {"
            "try {"
              "$cpu=$item.TotalProcessorTime.Ticks;"
              "$now=$clock.Elapsed.Ticks;"
              "if ($started -eq $first[0] -and $cpu -ge $first[1]) {"
                "$delta=$cpu-$first[1]; $duration=$now-$first[2];"
              "};"
            "} catch {};"
          "};"
          "[Console]::WriteLine('PROC|'+$procId.ToString($inv)+'|'+"
            "$ws.ToString($inv)+'|'+$hex+'|'+$delta.ToString($inv)+'|'+"
            "$duration.ToString($inv)+'|'+$started.ToString($inv));"
        "} catch { $skipped++; };"
      "};"
      "[Console]::WriteLine('PROCS|OK|'+$skipped.ToString($inv)+'|'+"
        "$enumErrors.Count.ToString($inv));"
    "} catch { [Console]::WriteLine('PROCS|ERROR'); };";

static const char protocol_end[] = "[Console]::WriteLine('END');";

static int run_snapshot(const char *script, Snapshot *snapshot, char *error, size_t error_size)
{
    CommandResult result;
    if (powershell_run(script, &result, error, error_size) < 0) return -1;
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
    return status;
}

int collect_windows(Snapshot *snapshot, char *error, size_t error_size)
{
    char script[sizeof(protocol_header) + sizeof(memory_script) + sizeof(disk_script) +
                sizeof(cpu_script) + sizeof(process_script) + sizeof(protocol_end)];
    snprintf(script, sizeof(script), "%s%s%s%s%s%s", protocol_header, memory_script,
             cpu_script, process_script, disk_script, protocol_end);
    int status = run_snapshot(script, snapshot, error, error_size);
    if (status == 0)
        snapshot_sort(snapshot);
    return status;
}

int collect_disks(DriveInfo drives[DRIVE_COUNT], time_t *collected_at)
{
    static const char disk_only[] =
        "$null='DoctorDiskOnly';"
        "[Console]::WriteLine('MEM|ERROR');"
        "[Console]::WriteLine('PROCS|ERROR');";
    char script[sizeof(protocol_header) + sizeof(disk_script) + sizeof(disk_only) + sizeof(protocol_end)];
    char error[256];
    Snapshot disks = {0};
    snprintf(script, sizeof(script), "%s%s%s%s", protocol_header, disk_script, disk_only, protocol_end);
    if (run_snapshot(script, &disks, error, sizeof(error)) < 0)
        return -1;

    int status = -1;
    for (size_t i = 0; i < DRIVE_COUNT; ++i) {
        if (disks.drives[i].total_bytes) {
            memcpy(drives, disks.drives, sizeof(disks.drives));
            *collected_at = disks.collected_at;
            status = 0;
            break;
        }
    }
    snapshot_free(&disks);
    return status;
}
