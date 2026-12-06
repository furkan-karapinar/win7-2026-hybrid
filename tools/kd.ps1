# kd reads its stdin (kdlogs\triage.txt) only when the target breaks in, so the triage runs at the first bugcheck.
# Attach kd.exe to the QEMU COM1 (tcp 127.0.0.1:5555+Inst) and log everything. On a break (bugcheck / assert) it runs
# the triage commands from the command file and resumes or quits. Claude, 2026-11-26.
param([string]$Log = "$PSScriptRoot\..\kdlogs\q.txt", [switch]$Quit, [int]$Inst = 1, [string]$Cmds = '', [string]$KdExtra = '', [string]$Pipe = '')
$root = (Resolve-Path "$PSScriptRoot\..").Path
$kd = 'C:\Program Files\WindowsApps\Microsoft.WinDbg_1.2611.4001.0_x64__8wekyb3d8bbwe\amd64\kd.exe'
if (-not (Test-Path $kd)) { $kd = (Get-ChildItem 'C:\Program Files\WindowsApps' -Directory -Filter 'Microsoft.WinDbg_*' | Sort-Object Name | Select-Object -Last 1).FullName + '\amd64\kd.exe' }
$sym = "$root\bin\symbols\19041.1288;$root\bin\symbols\7601.17514;srv*$root\bin\symcache*https://msdl.microsoft.com/download/symbols"
$cmdFile = Join-Path $root "kdlogs\triage$Inst.txt"
$body = if ($Cmds) { $Cmds } else { @"
.echo ==== TRIAGE ====
.reload
!analyze -v
r
kv 30
lmn
.echo ==== END TRIAGE ====
"@ }
$body + $(if ($Quit) { "`nq" } else { "`ng" }) | Set-Content $cmdFile -Encoding ASCII
New-Item -ItemType Directory -Force (Split-Path $Log) | Out-Null
# kd runs under kdhost.ps1: stdin is an open pipe (a file stdin made kd spin at EOF and leak IRPs), plus host guard.
$qpid = 0; $pf = "$root\vm\qemu$Inst.pid"; if (-not $Pipe -and (Test-Path $pf)) { $qpid = [int](Get-Content $pf) }
$kpf = "$root\kdlogs\kd$Inst.pid"; Remove-Item $kpf -ErrorAction SilentlyContinue
$kaf = "$root\kdlogs\kdargs$Inst.txt"; Set-Content $kaf -Encoding utf8 -Value "$KdExtra -k $(if ($Pipe) { "com:pipe,port=$Pipe,resets=0,reconnect" } else { "com:ipport=$(5555 + $Inst),port=127.0.0.1,reconnect" }) -y `"$sym`" -logo `"$Log`""
Start-Process powershell -WindowStyle Hidden -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSScriptRoot\kdhost.ps1`"",
    '-Kd', "`"$kd`"", '-KdArgsFile', "`"$kaf`"", '-CmdFile', "`"$cmdFile`"", '-PidFile', "`"$kpf`"", '-QemuPid', $qpid) | Out-Null
for ($i = 0; $i -lt 20 -and -not (Test-Path $kpf); $i++) { Start-Sleep -Milliseconds 250 }
"kd pid $(Get-Content $kpf -ErrorAction SilentlyContinue) -> $Log (kdhost guard on)"



