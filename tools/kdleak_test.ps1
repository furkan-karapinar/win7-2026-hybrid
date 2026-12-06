# Measure nonpaged-pool growth caused by kd.exe transport variants (VM paused, 8 s each). Claude, 2026-11-27.
$root = (Resolve-Path "$PSScriptRoot\..").Path
$kd = (Get-ChildItem 'C:\Program Files\WindowsApps' -Directory -Filter 'Microsoft.WinDbg_*' | Sort-Object Name | Select-Object -Last 1).FullName + '\amd64\kd.exe'
function Get-Pool { [int]((Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory).PoolNonpagedBytes / 1MB) }
$variants = [ordered]@{
    'tcp reconnect'    = @{ q = 'tcp:127.0.0.1:5557,server,nowait'; k = 'com:ipport=5557,port=127.0.0.1,reconnect' }
    'tcp no-reconnect' = @{ q = 'tcp:127.0.0.1:5557,server,nowait'; k = 'com:ipport=5557,port=127.0.0.1' }
    'pipe reconnect'   = @{ q = 'pipe:kdq2'; k = 'com:pipe,port=\\.\pipe\kdq2,resets=0,reconnect' }
    'pipe no-reconnect'= @{ q = 'pipe:kdq2'; k = 'com:pipe,port=\\.\pipe\kdq2,resets=0' }
}
foreach ($n in $variants.Keys) {
    $v = $variants[$n]
    $q = Start-Process 'C:\Program Files\qemu\qemu-system-x86_64.exe' -PassThru -WindowStyle Hidden -ArgumentList @(
        '-M', 'q35', '-m', '256', '-accel', 'tcg', '-S', '-display', 'none', '-serial', $v.q)
    Start-Sleep 2
    $p0 = Get-Pool
    $k = Start-Process $kd -PassThru -WindowStyle Hidden -ArgumentList @('-k', $v.k)
    $max = 0
    for ($i = 0; $i -lt 16; $i++) {
        Start-Sleep -Milliseconds 500
        $d = (Get-Pool) - $p0; if ($d -gt $max) { $max = $d }
        if ($d -gt 800) { break }   # safety
    }
    $reads = (Get-CimInstance Win32_Process -Filter "ProcessId=$($k.Id)").ReadOperationCount
    Stop-Process -Id $k.Id, $q.Id -Force -ErrorAction SilentlyContinue
    '{0,-18} pool +{1} MB in {2:n1}s, kd reads {3}' -f $n, $max, (($i + 1) / 2), $reads
    for ($j = 0; $j -lt 60 -and (Get-Process -Id $k.Id -ErrorAction SilentlyContinue); $j++) { Start-Sleep 1 }
    Start-Sleep 2
}
