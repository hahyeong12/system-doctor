$ErrorActionPreference = 'Stop'

function Close-Verified($process, [int]$expectedId, [long]$ticks) {
    if ($process.Id -ne $expectedId -or $process.StartTime.ToUniversalTime().Ticks -ne $ticks) {
        return 'DENIED'
    }
    $held = $process.SafeHandle
    if ($held.IsInvalid -or $held.IsClosed) { return 'DENIED' }
    $process.Refresh()
    if ($process.HasExited -or $process.StartTime.ToUniversalTime().Ticks -ne $ticks -or
        $process.MainWindowHandle -eq [IntPtr]::Zero -or !$process.CloseMainWindow()) {
        return 'DENIED'
    }
    if ($process.WaitForExit(3000)) { return 'EXITED' }
    return 'REQUESTED'
}

$target = $null
try {
    $mode = [Console]::ReadLine()
    if ($mode -ceq 'PROBE') {
        $probeScript = @'
Add-Type -AssemblyName System.Windows.Forms
$form = New-Object Windows.Forms.Form
$form.Text = 'System Doctor - disposable close test'
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 15000
$timer.Add_Tick({ $form.Close() })
$timer.Start()
[void]$form.ShowDialog()
'@
        $info = New-Object Diagnostics.ProcessStartInfo
        $info.FileName = Join-Path $PSHOME 'powershell.exe'
        $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($probeScript))
        $info.Arguments = '-NoProfile -STA -NonInteractive -EncodedCommand '+$encoded
        $info.UseShellExecute = $false
        $info.CreateNoWindow = $true
        $info.RedirectStandardInput = $true
        $info.RedirectStandardOutput = $true
        $info.RedirectStandardError = $true
        $target = [Diagnostics.Process]::Start($info)
        $target.StandardInput.Close()
        $pidAtStart = $target.Id
        $started = $target.StartTime.ToUniversalTime().Ticks
        for ($i=0; $i -lt 40; ++$i) {
            Start-Sleep -Milliseconds 150
            $target.Refresh()
            if ($target.HasExited -or $target.MainWindowHandle -ne [IntPtr]::Zero) { break }
        }
        if ((Close-Verified $target $pidAtStart ($started-1)) -ne 'DENIED' -or $target.HasExited) {
            throw 'invalid probe state'
        }
        if ((Close-Verified $target $pidAtStart $started) -ne 'EXITED') { throw 'probe not closed' }
        [Console]::WriteLine('APP|PROBE-OK')
    } elseif ($mode -ceq 'CLOSE') {
        $idText = [Console]::ReadLine()
        $startText = [Console]::ReadLine()
        $name = [Console]::ReadLine()
        if ($idText -cnotmatch '^[1-9][0-9]{0,9}$' -or $startText -cnotmatch '^[1-9][0-9]{0,18}$' -or
            $name -notin @('chrome','msedge','Code','firefox')) { throw 'invalid selection' }
        $targetId = [int]$idText
        $started = [long]$startText
        $target = Get-Process -Id $targetId -ErrorAction Stop
        if ($target.ProcessName -ine $name -or $target.StartTime.ToUniversalTime().Ticks -ne $started) {
            throw 'identity changed'
        }
        $held = $target.SafeHandle
        if ($held.IsInvalid -or $held.IsClosed) { throw 'no process handle' }

        $record = Get-CimInstance Win32_Process -Filter ('ProcessId='+$targetId)
        $caller = [Security.Principal.WindowsIdentity]::GetCurrent()
        $owner = Invoke-CimMethod -InputObject $record -MethodName GetOwnerSid
        if ($owner.ReturnValue -ne 0 -or $owner.Sid -ne $caller.User.Value -or
            $target.SessionId -ne [Diagnostics.Process]::GetCurrentProcess().SessionId) {
            throw 'different owner or session'
        }
        switch ($name.ToLowerInvariant()) {
            'chrome' { $relative = 'Google\Chrome\Application\chrome.exe'; $publisher = 'Google LLC' }
            'msedge' { $relative = 'Microsoft\Edge\Application\msedge.exe'; $publisher = 'Microsoft Corporation' }
            'code' { $relative = 'Microsoft VS Code\Code.exe'; $publisher = 'Microsoft Corporation' }
            'firefox' { $relative = 'Mozilla Firefox\firefox.exe'; $publisher = 'Mozilla Corporation' }
        }
        $locations = @($env:ProgramFiles,${env:ProgramFiles(x86)})
        if ($name -ieq 'Code') { $locations += (Join-Path $env:LOCALAPPDATA 'Programs') }
        if ($name -ieq 'chrome') { $locations += $env:LOCALAPPDATA }
        $paths = @($locations | Where-Object {$_} | ForEach-Object { Join-Path $_ $relative })
        $image = $target.Path
        if (!$image -or $image -notin $paths) { throw 'unrecognized install path' }
        $signature = Get-AuthenticodeSignature -LiteralPath $image
        if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.GetNameInfo('SimpleName',$false) -ne $publisher) {
            throw 'unverified publisher'
        }
        [Console]::WriteLine('APP|'+(Close-Verified $target $targetId $started))
    } else {
        throw 'invalid operation'
    }
} catch {
    [Console]::WriteLine('APP|DENIED')
} finally {
    if ($null -ne $target) { $target.Dispose() }
}
