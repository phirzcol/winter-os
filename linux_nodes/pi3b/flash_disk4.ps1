$ErrorActionPreference = 'Stop'

$imgPath = 'e:\papp_work\pi3b_brain\pi3b-brain.img'
$diskNum = 4
$logPath = 'e:\papp_work\pi3b_brain\flash_disk4.log'

function Log($msg) {
    $line = "[$(Get-Date -Format 'HH:mm:ss')] $msg"
    Write-Host $line
    Add-Content -Path $logPath -Value $line
}

Set-Content -Path $logPath -Value "=== Pi3B-Brain Disk 4 Flasher ==="

if (-not (Test-Path $imgPath)) {
    throw "Image not found: $imgPath"
}

$disk = Get-Disk -Number $diskNum
if ($disk.BusType -ne 'USB' -or $disk.FriendlyName -notmatch 'NORELSYS' -or $disk.Size -gt 300GB -or $disk.Size -lt 200GB) {
    throw "SAFETY ABORT: Disk $diskNum does not match expected 256GB NORELSYS USB SD card! Got: $($disk.FriendlyName) / $($disk.BusType) / $($disk.Size)"
}
Log "Verified target: Disk $diskNum ($($disk.FriendlyName), $([math]::Round($disk.Size/1GB, 1)) GB, USB)"

Log "Clearing existing partitions on Disk $diskNum so Windows releases H:..."
Get-Partition -DiskNumber $diskNum -ErrorAction SilentlyContinue | Remove-Partition -Confirm:$false -ErrorAction SilentlyContinue
Set-Disk -Number $diskNum -IsOffline $true -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
Set-Disk -Number $diskNum -IsOffline $false -ErrorAction SilentlyContinue
Set-Disk -Number $diskNum -IsReadOnly $false -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500

# Use Win32 CreateFile for raw PhysicalDrive4 writing
Add-Type -TypeDefinition @"
using System;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

public static class RawDiskWriter {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Auto)]
    static extern SafeFileHandle CreateFile(
        string lpFileName, uint dwDesiredAccess, uint dwShareMode,
        IntPtr lpSecurityAttributes, uint dwCreationDisposition,
        uint dwFlagsAndAttributes, IntPtr hTemplateFile);

    const uint GENERIC_WRITE = 0x40000000;
    const uint FILE_SHARE_READ = 0x00000001;
    const uint FILE_SHARE_WRITE = 0x00000002;
    const uint OPEN_EXISTING = 3;
    const uint FILE_FLAG_WRITE_THROUGH = 0x80000000;

    public static void WriteImage(string imgPath, string drivePath, Action<long, long> onProgress) {
        using (var src = new FileStream(imgPath, FileMode.Open, FileAccess.Read, FileShare.Read, 4 * 1024 * 1024)) {
            SafeFileHandle h = CreateFile(drivePath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                          IntPtr.Zero, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, IntPtr.Zero);
            if (h.IsInvalid) {
                throw new IOException("CreateFile failed for " + drivePath + ", Win32Error=" + Marshal.GetLastWin32Error());
            }
            using (h)
            using (var dst = new FileStream(h, FileAccess.Write, 4 * 1024 * 1024)) {
                byte[] buf = new byte[4 * 1024 * 1024];
                long total = src.Length;
                long written = 0;
                int n;
                while ((n = src.Read(buf, 0, buf.Length)) > 0) {
                    int aligned = (n + 511) & ~511;
                    if (aligned > n) Array.Clear(buf, n, aligned - n);
                    dst.Write(buf, 0, aligned);
                    written += n;
                    onProgress(written, total);
                }
                dst.Flush();
            }
        }
    }
}
"@

$imgSize = (Get-Item $imgPath).Length
Log "Writing $([math]::Round($imgSize/1MB, 1)) MB to \\.\PhysicalDrive$diskNum ..."
$sw = [System.Diagnostics.Stopwatch]::StartNew()
$script:lastPct = -1

[RawDiskWriter]::WriteImage($imgPath, "\\.\PhysicalDrive$diskNum", [Action[long,long]]{
    param($done, $tot)
    $pct = [int](($done * 100) / $tot)
    if ($pct -ne $script:lastPct -and ($pct % 5 -eq 0 -or $pct -eq 100)) {
        $script:lastPct = $pct
        $mbps = if ($sw.Elapsed.TotalSeconds -gt 0.1) { ($done / 1MB) / $sw.Elapsed.TotalSeconds } else { 0 }
        Log ("Progress: {0,3}% ({1:N0}/{2:N0} MB, {3:N1} MB/s)" -f $pct, ($done/1MB), ($tot/1MB), $mbps)
    }
})

$sw.Stop()
Log ("Write complete in {0:N1}s! Refreshing partitions..." -f $sw.Elapsed.TotalSeconds)
Update-Disk -Number $diskNum -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2
$parts = Get-Partition -DiskNumber $diskNum -ErrorAction SilentlyContinue | Format-Table -AutoSize | Out-String
Log $parts
Log "DONE_OK"
