$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.Encoding]::ASCII
$inv = [Globalization.CultureInfo]::InvariantCulture

try {
    $mode = [Console]::ReadLine()
    if ($mode -notin @('SCAN','RECYCLE','PROBE')) { throw 'invalid operation' }

    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

public static class DoctorFile {
    [StructLayout(LayoutKind.Sequential)]
    struct FileInfoData {
        public uint Attributes, CreatedLow, CreatedHigh, AccessLow, AccessHigh;
        public uint WriteLow, WriteHigh, Volume, SizeHigh, SizeLow, Links, IdHigh, IdLow;
    }
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security,
                                            uint disposition, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle handle, out FileInfoData info);
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)]
    static extern int SHCreateItemFromParsingName(string path, IntPtr bind, ref Guid iid,
                                                    out IShellItem item);

    // Hidden/system, directory, reparse, offline, encrypted and cloud recall attributes.
    public const uint UnsafeAttributes = 0x00445416;

    public static string Stamp(string path) {
        // Open the entry itself rather than following a final reparse point.
        using (var file = CreateFile(path, 0x80, 7, IntPtr.Zero, 3, 0x00200000, IntPtr.Zero)) {
            FileInfoData info;
            if (file.IsInvalid || !GetFileInformationByHandle(file, out info))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            if ((info.Attributes & UnsafeAttributes) != 0 || info.Links != 1)
                throw new IOException("unsupported entry");
            return String.Format(CultureInfo.InvariantCulture,
                "{0:X8}{1:X8}{2:X8}{3:X8}{4:X8}{5:X8}{6:X8}{7:X8}{8:X8}{9:X8}",
                info.Volume, info.IdHigh, info.IdLow, info.CreatedHigh, info.CreatedLow,
                info.WriteHigh, info.WriteLow, info.SizeHigh, info.SizeLow, info.Attributes);
        }
    }

    [ComImport, Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IShellItem {}

    [ComImport, Guid("947AAB5F-0A5C-4C13-B4D6-4BF7836FC9F8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IFileOperation {
        // Unused declarations retain their native vtable slots.
        void Advise(); void Unadvise();
        void SetOperationFlags(uint flags);
        void SetProgressMessage(); void SetProgressDialog(); void SetProperties(); void SetOwnerWindow();
        void ApplyPropertiesToItem(); void ApplyPropertiesToItems();
        void RenameItem(); void RenameItems(); void MoveItem(); void MoveItems(); void CopyItem(); void CopyItems();
        void DeleteItem(IShellItem item, [MarshalAs(UnmanagedType.Interface)] IProgressSink sink);
        void DeleteItems(); void NewItem();
        void PerformOperations();
        void GetAnyOperationsAborted([MarshalAs(UnmanagedType.Bool)] out bool aborted);
    }

    [ComVisible(true), Guid("04B0F1A7-9490-44BC-96E1-4296A31252E2"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IProgressSink {
        [PreserveSig] int StartOperations();
        [PreserveSig] int FinishOperations(int result);
        [PreserveSig] int PreRenameItem(uint flags, IntPtr item, IntPtr name);
        [PreserveSig] int PostRenameItem(uint flags, IntPtr item, IntPtr name, int result, IntPtr created);
        [PreserveSig] int PreMoveItem(uint flags, IntPtr item, IntPtr folder, IntPtr name);
        [PreserveSig] int PostMoveItem(uint flags, IntPtr item, IntPtr folder, IntPtr name, int result, IntPtr created);
        [PreserveSig] int PreCopyItem(uint flags, IntPtr item, IntPtr folder, IntPtr name);
        [PreserveSig] int PostCopyItem(uint flags, IntPtr item, IntPtr folder, IntPtr name, int result, IntPtr created);
        [PreserveSig] int PreDeleteItem(uint flags, IntPtr item);
        [PreserveSig] int PostDeleteItem(uint flags, IntPtr item, int result, IntPtr created);
        [PreserveSig] int PreNewItem(uint flags, IntPtr folder, IntPtr name);
        [PreserveSig] int PostNewItem(uint flags, IntPtr folder, IntPtr name, IntPtr template, uint attributes, int result, IntPtr created);
        [PreserveSig] int UpdateProgress(uint total, uint done);
        [PreserveSig] int ResetTimer();
        [PreserveSig] int PauseTimer();
        [PreserveSig] int ResumeTimer();
    }

    [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
    public sealed class RecycleSink : IProgressSink {
        const int Abort = unchecked((int)0x80004004);
        readonly string path, expected;
        public bool Recycled;
        public uint ObservedFlags;
        public int ObservedResult;
        public RecycleSink(string path, string expected) { this.path = path; this.expected = expected; }
        public int PreDeleteItem(uint flags, IntPtr item) {
            ObservedFlags = flags;
            // Reject a Shell request that does not advertise recycling, and check identity again.
            try { return (flags & 0x80) != 0 && Stamp(path) == expected ? 0 : Abort; }
            catch { return Abort; }
        }
        public int PostDeleteItem(uint flags, IntPtr item, int result, IntPtr created) {
            ObservedResult = result;
            Recycled = result >= 0 && created != IntPtr.Zero;
            return 0;
        }
        public int StartOperations() { return 0; }
        public int FinishOperations(int result) { return 0; }
        public int PreRenameItem(uint f, IntPtr i, IntPtr n) { return Abort; }
        public int PostRenameItem(uint f, IntPtr i, IntPtr n, int r, IntPtr c) { return 0; }
        public int PreMoveItem(uint f, IntPtr i, IntPtr d, IntPtr n) { return Abort; }
        public int PostMoveItem(uint f, IntPtr i, IntPtr d, IntPtr n, int r, IntPtr c) { return 0; }
        public int PreCopyItem(uint f, IntPtr i, IntPtr d, IntPtr n) { return Abort; }
        public int PostCopyItem(uint f, IntPtr i, IntPtr d, IntPtr n, int r, IntPtr c) { return 0; }
        public int PreNewItem(uint f, IntPtr d, IntPtr n) { return Abort; }
        public int PostNewItem(uint f, IntPtr d, IntPtr n, IntPtr t, uint a, int r, IntPtr c) { return 0; }
        public int UpdateProgress(uint total, uint done) { return 0; }
        public int ResetTimer() { return 0; }
        public int PauseTimer() { return 0; }
        public int ResumeTimer() { return 0; }
    }

    public static bool Recycle(string path, string expected) {
        if (Stamp(path) != expected)
            return false;
        var shellId = new Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE");
        IShellItem item;
        Marshal.ThrowExceptionForHR(SHCreateItemFromParsingName(path, IntPtr.Zero, ref shellId, out item));
        try {
            var cls = Type.GetTypeFromCLSID(new Guid("3AD05575-8857-4850-9277-11B85BDB8E09"));
            var operation = (IFileOperation)Activator.CreateInstance(cls);
            try {
                // Recycle only, no elevated prompt, no error UI, single item, no connected files.
                operation.SetOperationFlags(0x00080000 | 0x00100000 | 0x20000000 | 0x7404);
                var sink = new RecycleSink(path, expected);
                operation.DeleteItem(item, sink);
                operation.PerformOperations();
                bool aborted;
                operation.GetAnyOperationsAborted(out aborted);
                bool success = !aborted && sink.Recycled && !File.Exists(path);
                if (!success)
                    Console.Error.WriteLine("Shell recycle not verified (aborted={0}, flags={1:X}, result={2:X})",
                                            aborted, sink.ObservedFlags, sink.ObservedResult);
                return success;
            } finally { Marshal.ReleaseComObject(operation); }
        } finally { Marshal.ReleaseComObject(item); }
    }
}
'@

    # Accept only the default local Downloads folder. Never follow redirected profiles or junctions.
    $profileRoot = [IO.Path]::GetFullPath([Environment]::GetFolderPath('UserProfile'))
    $root = [IO.Path]::Combine($profileRoot, 'Downloads')
    $drive = New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($root))
    if ($drive.DriveType -ne 'Fixed' -or $drive.DriveFormat -ne 'NTFS') { throw 'nonlocal scope' }
    for ($dir = New-Object IO.DirectoryInfo $root; $null -ne $dir; $dir = $dir.Parent) {
        if (!$dir.Exists -or ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            $dir.Name -match '^OneDrive(?:$|[ -])') { throw 'scope denied' }
        foreach ($marker in @('.git','.hg','.svn')) {
            if (Test-Path -LiteralPath ([IO.Path]::Combine($dir.FullName,$marker))) { throw 'project scope' }
        }
    }
    foreach ($protected in @($env:OneDrive,$env:OneDriveConsumer,$env:OneDriveCommercial,
        $env:SystemRoot,$env:ProgramFiles,${env:ProgramFiles(x86)},$env:ProgramData,$env:LOCALAPPDATA,$env:APPDATA)) {
        if (!$protected) { continue }
        $parent = [IO.Path]::GetFullPath($protected).TrimEnd('\')
        if ($root -ieq $parent -or $root.StartsWith(($parent+'\'),[StringComparison]::OrdinalIgnoreCase)) {
            throw 'protected scope'
        }
    }

    function ToHex([string]$value) {
        [BitConverter]::ToString([Text.Encoding]::UTF8.GetBytes($value)).Replace('-','')
    }
    function IsCandidate([string]$name) {
        $name -cmatch '^[^\\/:\p{C}]+$' -and $name.Length -le 255 -and
        [IO.Path]::GetExtension($name) -in @('.jpg','.jpeg','.png','.gif','.webp','.mp4','.mov','.mkv','.webm','.mp3','.wav','.pdf')
    }

    function Resolve-Selection([string]$encoded) {
        if ($encoded -cnotmatch '^(?:[0-9A-F]{2}){1,1020}$') { throw 'invalid selection' }
        [byte[]]$bytes = for ($i=0; $i -lt $encoded.Length; $i+=2) {
            [Convert]::ToByte($encoded.Substring($i,2),16)
        }
        $name = (New-Object Text.UTF8Encoding($false,$true)).GetString($bytes)
        if (!(IsCandidate $name)) { throw 'excluded selection' }
        $path = [IO.Path]::GetFullPath([IO.Path]::Combine($root,$name))
        if ([IO.Path]::GetDirectoryName($path) -cne $root -or (ToHex ([IO.Path]::GetFileName($path))) -cne $encoded) {
            throw 'path changed'
        }
        return $path
    }

    if ($mode -eq 'SCAN') {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $items = New-Object 'System.Collections.Generic.List[object]'
        $seen = 0; $skipped = 0; $bounded = 0
        foreach ($file in [IO.Directory]::EnumerateFiles($root, '*', [IO.SearchOption]::TopDirectoryOnly)) {
            if ($seen -ge 1500 -or $clock.ElapsedMilliseconds -ge 2500) { $bounded=1; break }
            ++$seen
            try {
                $name = [IO.Path]::GetFileName($file)
                if (!(IsCandidate $name)) { continue }
                $meta = New-Object IO.FileInfo $file
                if ([int]$meta.Attributes -band [DoctorFile]::UnsafeAttributes) { ++$skipped; continue }
                $stamp = [DoctorFile]::Stamp($file)
                $size = [Convert]::ToUInt64($stamp.Substring(56,16),16)
                $date = [DateTime]::FromFileTimeUtc([Convert]::ToInt64($stamp.Substring(40,16),16))
                $items.Add([pscustomobject]@{Name=$name; Size=$size; Date=$date; Stamp=$stamp})
            } catch { ++$skipped }
        }
        [Console]::WriteLine('FILES|'+(ToHex $root)+'|'+$seen+'|'+$skipped+'|'+$bounded)
        foreach ($item in ($items | Sort-Object -Property @{Expression='Size';Descending=$true},Name | Select-Object -First 15)) {
            [Console]::WriteLine('FILE|'+(ToHex $item.Name)+'|'+$item.Size.ToString($inv)+'|'+
                $item.Date.ToString('yyyy-MM-dd HH:mm:ss',$inv)+'|'+$item.Stamp)
        }
        [Console]::WriteLine('FILES|END')
    } elseif ($mode -eq 'RECYCLE') {
        $encoded = [Console]::ReadLine()
        $expected = [Console]::ReadLine()
        $expectedRoot = [Console]::ReadLine()
        if ($expected -cnotmatch '^[0-9A-F]{80}$' -or $expectedRoot -cne (ToHex $root)) {
            throw 'invalid selection'
        }
        $path = Resolve-Selection $encoded
        if (![DoctorFile]::Recycle($path,$expected)) { throw 'unconfirmed' }
        [Console]::WriteLine('FILES|RECYCLED')
    } else {
        function New-ProbeFile([string]$suffix) {
            $name = 'SystemDoctor-dummy-'+[Guid]::NewGuid().ToString('N')+$suffix+'.png'
            $path = Resolve-Selection (ToHex $name)
            $test = [IO.File]::Open($path,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
            try { $test.WriteByte(83) } finally { $test.Dispose() }
            [pscustomobject]@{Path=$path; Stamp=[DoctorFile]::Stamp($path)}
        }
        $first = New-ProbeFile ('-'+[char]0xD55C+[char]0xAE00+' [file] '+[char]39+' '+[char]36)
        $second = New-ProbeFile ''
        $third = New-ProbeFile ''
        if ([DoctorFile]::Recycle($second.Path,$first.Stamp) -or ![IO.File]::Exists($second.Path)) {
            throw 'different file ID was accepted'
        }
        [IO.File]::AppendAllText($second.Path,'changed')
        $firstMoved = [DoctorFile]::Recycle($first.Path,$first.Stamp)
        $secondMoved = [DoctorFile]::Recycle($second.Path,$second.Stamp)
        $thirdMoved = [DoctorFile]::Recycle($third.Path,$third.Stamp)
        if (!$firstMoved -or $secondMoved -or !$thirdMoved -or ![IO.File]::Exists($second.Path)) {
            throw 'mixed recycle results unconfirmed'
        }
        if (![DoctorFile]::Recycle($second.Path,[DoctorFile]::Stamp($second.Path))) {
            throw 'retry of owned dummy unconfirmed'
        }
        [Console]::WriteLine('FILES|PROBE-OK')
    }
} catch {
    [Console]::WriteLine('FILES|ERROR')
    if ($mode -eq 'PROBE') { [Console]::Error.WriteLine($_.Exception.GetType().FullName) }
    exit 1
}
