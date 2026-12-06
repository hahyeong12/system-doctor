$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
function Clean([string]$text) {
    $text = ($text -replace '\p{C}', ' ').Trim()
    if ($text.Length -gt 180) { $text = $text.Substring(0,180) }
    return $text
}
$rules = @(
    @('^Google Chrome$', '^Google (LLC|Inc[.]?)$', 'chrome', '^GoogleChrome'),
    @('^Microsoft Edge$', '^Microsoft Corporation$', 'msedge', '^MicrosoftEdge'),
    @('^Microsoft Visual Studio Code( \(User\))?$', '^Microsoft Corporation$', 'Code', '^VSCode'),
    @('^Mozilla Firefox(?: \(.+\))?$', '^Mozilla( Corporation)?$', 'firefox', '^Firefox'),
    @('^MySQL Server [0-9.]+$', '^Oracle', 'mysqld', '^MySQL')
)
$startup = @()
$startupReadable = $true
try {
    foreach ($hive in @([Microsoft.Win32.Registry]::CurrentUser,[Microsoft.Win32.Registry]::LocalMachine)) {
        foreach ($sub in @('Software\Microsoft\Windows\CurrentVersion\Run','Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Run')) {
            $key = $hive.OpenSubKey($sub)
            if ($null -eq $key) { continue }
            try {
                foreach ($entry in $key.GetValueNames()) {
                    $cmd = [string]$key.GetValue($entry)
                    if ($cmd -match '^\s*(?:"([^"]+\.exe)"|([^"]+?\.exe))(?=\s|$)') {
                        $startup += [IO.Path]::GetFileName(($Matches[1]+$Matches[2]))
                    }
                }
            } finally { $key.Dispose() }
        }
    }
    $shell = New-Object -ComObject WScript.Shell
    foreach ($where in @('Startup','CommonStartup')) {
        $path = [Environment]::GetFolderPath($where)
        if (!$path -or ![IO.Directory]::Exists($path)) { continue }
        foreach ($item in (Get-ChildItem -LiteralPath $path -File -Filter '*.lnk' | Select-Object -First 100)) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
            $link = $shell.CreateShortcut($item.FullName)
            $startup += [IO.Path]::GetFileName($link.TargetPath)
        }
    }
} catch { $startupReadable = $false }

$partial = $false
$rows = @{}
foreach ($source in @(
    @([Microsoft.Win32.Registry]::CurrentUser, 'Software\Microsoft\Windows\CurrentVersion\Uninstall', '사용자'),
    @([Microsoft.Win32.Registry]::LocalMachine, 'Software\Microsoft\Windows\CurrentVersion\Uninstall', 'PC'),
    @([Microsoft.Win32.Registry]::LocalMachine, 'Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall', 'PC (32-bit)')
)) {
    try {
        $base = $source[0].OpenSubKey($source[1])
        if ($null -eq $base) { continue }
        try {
            foreach ($name in ($base.GetSubKeyNames() | Select-Object -First 1000)) {
                try {
                    $entry = $base.OpenSubKey($name)
                    if ($null -eq $entry) { continue }
                    try {
                        $title = Clean $entry.GetValue('DisplayName')
                        if (!$title) { continue }
                        $vendor = Clean $entry.GetValue('Publisher')
                        $version = Clean $entry.GetValue('DisplayVersion')
                        $date = Clean $entry.GetValue('InstallDate')
                        if ($date -match '^[0-9]{8}$') { $date = $date.Substring(0,4)+'-'+$date.Substring(4,2)+'-'+$date.Substring(6,2) }
                        else { $date = '' }
                        $protected = $entry.GetValue('SystemComponent') -eq 1 -or
                            $entry.GetValue('ReleaseType') -in @('Security Update','Hotfix','Update Rollup') -or
                            ($vendor -match '^Microsoft' -and $title -match '^(Microsoft Defender|Windows (Security|Update)|Microsoft Visual C\+\+)')
                        $proc = ''
                        if (!$protected) {
                            foreach ($rule in $rules) {
                                if ($title -match $rule[0] -and $vendor -match $rule[1]) {
                                    $proc = $rule[2]
                                    break
                                }
                            }
                        }
                        $registered = if ($proc -and ($startup -contains ($proc+'.exe'))) { 'Y' }
                                      elseif ($proc -and $startupReadable) { 'N' } else { '?' }
                        $tag = if ($protected -or $proc -eq 'mysqld') { 'P' } elseif ($proc) { 'A' } else { '?' }
                        $key = $title+[char]31+$vendor+[char]31+$version+[char]31+$source[2]
                        if (!$rows.ContainsKey($key)) {
                            $rows[$key] = @($title,$vendor,$version,$source[2],$date,$proc,$registered,$tag) -join [char]9
                        }
                    } finally { $entry.Dispose() }
                } catch { $partial = $true }
            }
        } finally { $base.Dispose() }
    } catch { $partial = $true }
}
if ($rows.Count -gt 600) { $partial = $true }
[Console]::WriteLine('PROGRAMS|'+[int]$partial)
foreach ($key in ($rows.Keys | Sort-Object | Select-Object -First 600)) { [Console]::WriteLine($rows[$key]) }
[Console]::WriteLine('PROGRAMS|END')
