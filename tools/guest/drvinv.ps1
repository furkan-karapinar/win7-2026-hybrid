# drvinv.ps1 - guest-side kernel driver inventory (PowerShell 2, run as SYSTEM by w7agent).
# One CSV line per kernel/file-system driver service: name,start,state,status,version,path
# N18 Faz D (sürücü uyumluluğu): which loaded drivers are still Win7 (6.1) on the 19041 kernel.
$out = 'C:\Users\Public\drvinv.csv'
$lines = @('name,start,state,exitcode,version,path')
foreach ($d in Get-WmiObject Win32_SystemDriver) {
    $p = $d.PathName
    if ($p) { $p = $p -replace '^\\\?\?\\', '' -replace '^\\SystemRoot', $env:SystemRoot -replace '^system32', "$env:SystemRoot\system32" }
    $v = ''
    if ($p -and (Test-Path $p)) { $v = (Get-Item $p).VersionInfo.FileVersion; if ($v) { $v = ($v -split ' ')[0] } }
    $lines += ('{0},{1},{2},{3},{4},{5}' -f $d.Name, $d.StartMode, $d.State, $d.ExitCode, $v, $p)
}
$lines | Out-File -Encoding ascii $out
"$($lines.Count - 1) drivers -> $out"
