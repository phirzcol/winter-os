$ErrorActionPreference = "Stop"
$log = "e:\papp_work\p4_linux_box\format_disk4_ps.log"
Start-Transcript -Path $log -Force

try {
    $d = Get-Disk -Number 4
    if ($d.BusType -ne "USB" -or $d.Size -ne 62534975488) {
        throw "Safety abort! Disk 4 is $($d.FriendlyName) ($($d.BusType), $($d.Size) bytes), not expected 64GB USB SD card."
    }
    Write-Host "Verified Disk 4: $($d.FriendlyName) ($($d.Size) bytes)"

    # Bring online if left offline by earlier wsl --mount attempt
    if ($d.IsOffline) { Set-Disk -Number 4 -IsOffline $false }
    if ($d.IsReadOnly) { Set-Disk -Number 4 -IsReadOnly $false }

    # Create Partition 1 (4 GB FAT32 'P4SHARE' on H:) if not already set up
    $existing = Get-Partition -DiskNumber 4 -ErrorAction SilentlyContinue
    if (-not ($existing | Where-Object { $_.PartitionNumber -eq 1 -and $_.DriveLetter -eq 'H' })) {
        Clear-Disk -Number 4 -RemoveData -Confirm:$false
        Initialize-Disk -Number 4 -PartitionStyle MBR -ErrorAction SilentlyContinue
        $p1 = New-Partition -DiskNumber 4 -Size 4GB -DriveLetter H -MbrType FAT32
        Format-Volume -Partition $p1 -FileSystem FAT32 -NewFileSystemLabel "P4SHARE" -Confirm:$false | Out-Null
    }

    # Partition 2: Remaining ~54.2 GB raw partition (Linux mke2fs formats as ext4 on Pico #1)
    if (-not (Get-Partition -DiskNumber 4 -ErrorAction SilentlyContinue | Where-Object { $_.PartitionNumber -eq 2 })) {
        $p2 = New-Partition -DiskNumber 4 -UseMaximumSize
    }

    Write-Host "Partitions created:"
    Get-Partition -DiskNumber 4 | Format-Table PartitionNumber, DriveLetter, MbrType, Size -AutoSize

    # Copy p4_sd_kit.tar.gz + setup_p4_sd.sh onto H:\
    Copy-Item "e:\papp_work\p4_linux_box\p4_sd_kit.tar.gz" "H:\p4_sd_kit.tar.gz" -Force
    Copy-Item "e:\papp_work\p4_linux_box\setup_p4_sd.sh" "H:\setup_p4_sd.sh" -Force
    Get-ChildItem H:\ | Format-Table Name, Length -AutoSize

    Write-Host "SUCCESS: Disk 4 (H:) partitioned and staged! Safely remove and insert into Pico #1."
} finally {
    Stop-Transcript
}
