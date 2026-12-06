# Owns a kd.exe session: starts kd with stdin as an OPEN pipe (not a file), writes the triage commands
# into it and keeps it open, and guards the host. Claude, 2026-11-27.
# Why: with stdin redirected from a file, kd hits EOF and re-reads stdin in a tight loop; every read
# left an IRP in nonpaged pool (2M reads / ~940 MB in 8 s) -> host RAM filled up twice.
# With an open pipe kd's stdin read simply blocks until we write.
# Guard (every 2 s): kill kd + QEMU if nonpaged pool > $MaxPoolMB or free RAM < $MinFreeMB; kill kd if QEMU exits.
param([string]$Kd, [string]$KdArgsFile, [string]$CmdFile, [string]$PidFile, [int]$QemuPid = 0,
      [int]$MaxPoolMB = 3072, [int]$MinFreeMB = 2048, [string]$Log = "$PSScriptRoot\..\kdlogs\kdwatch.log")
function Write-W($m) { "$(Get-Date -Format 'HH:mm:ss') $m" | Add-Content $Log }
$KdArgs = (Get-Content $KdArgsFile -Raw).Trim()
$psi = New-Object System.Diagnostics.ProcessStartInfo $Kd, $KdArgs
$psi.UseShellExecute = $false; $psi.RedirectStandardInput = $true; $psi.CreateNoWindow = $true
$p = [System.Diagnostics.Process]::Start($psi)
$p.Id | Set-Content $PidFile
foreach ($line in Get-Content $CmdFile) { $p.StandardInput.WriteLine($line) }
$p.StandardInput.Flush()          # stdin stays open: kd blocks on it instead of spinning at EOF
Write-W "start kd=$($p.Id) qemu=$QemuPid maxPool=$MaxPoolMB minFree=$MinFreeMB"
# Live commands (N18 Faz D.2): drop lines into kdlogs\kdin<N>.txt; they are piped to kd and the file is removed.
# kd runs them at its next break (e.g. trigger one from the guest with: rundll32 kernel32.dll,DebugBreak).
$inFile = $CmdFile -replace 'triage(\d*)\.txt$', 'kdin$1.txt'
while (-not $p.HasExited) {
    $m = Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory
    $pool = [int]($m.PoolNonpagedBytes / 1MB); $free = [int]$m.AvailableMBytes
    $why = $null
    if ($pool -gt $MaxPoolMB) { $why = "nonpaged pool $pool MB" }
    elseif ($free -lt $MinFreeMB) { $why = "free RAM $free MB" }
    elseif ($QemuPid -and -not (Get-Process -Id $QemuPid -ErrorAction SilentlyContinue)) { $why = 'qemu exited' }
    if ($why) {
        Write-W "KILL ($why)"
        foreach ($id in $p.Id, $QemuPid) { if ($id) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue } }
        break
    }
    if (Test-Path $inFile) {
        foreach ($line in Get-Content $inFile) { $p.StandardInput.WriteLine($line) }
        $p.StandardInput.Flush(); Remove-Item $inFile -ErrorAction SilentlyContinue; Write-W "kdin -> kd"
    }
    Start-Sleep 1
}
Write-W 'end'

