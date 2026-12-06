# Start a QEMU test VM (WHPX). Claude, 2026-11-26.
# -Disk     : vhd/qcow2 to boot.  -Snapshot: discard writes (disk stays exactly as staged).
# -Inst N   : instance number, so two VMs can run at once. Ports: QMP 4444+N, gdb 1234+N.
#             COM2 -> tcp 127.0.0.1:6666+N (guest w7agent service, client tools\agent.py).
#             Files: vm\ser_qN.log (COM1), vm\qemuN.log, vm\qemuN.pid.  -KdPipe: COM1 -> tcp 127.0.0.1:5555+N (named pipe leaked IRPs in kd)
param([string]$Disk = "$PSScriptRoot\..\vm\win7.vhd", [switch]$Snapshot, [switch]$Tcg, [switch]$Paused,
      [string]$Cpu = 'max,-cet-ss,-cet-ibt',  <#CET off: WHPX does not virtualize the CET MSRs/state; the 19041 kernel enables user shadow stacks and bugchecks 0x50 in wrussq (SSP 0, bn99)#> [int]$Mem = 2048, [int]$Smp = 1, [switch]$KdPipe, [int]$Inst = 0, [switch]$IrqOn,
      [string[]]$Extra = @(),  <# extra QEMU args, e.g. -Extra '-device','qemu-xhci','-device','usb-net' (N18 E.9) #>
      [switch]$Uefi)  # N18 E.3: OVMF (edk2) firmware; -Disk may be a raw disk such as \\.\PhysicalDrive2 (use with -Snapshot)
$root = (Resolve-Path "$PSScriptRoot\..").Path
if ($Disk -notlike '\\.\*') { $Disk = (Resolve-Path $Disk).Path }
$fmt = if ($Disk -like '\\.\*') { 'raw' } elseif ($Disk -like '*.vhd') { 'vpc' } else { 'qcow2' }
$pidf = "$root\vm\qemu$Inst.pid"
if (Test-Path $pidf) { Get-Process -Id (Get-Content $pidf) -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 1 }
Remove-Item "$root\vm\ser_q$Inst.log","$root\vm\qemu$Inst.log" -Force -ErrorAction SilentlyContinue
$accel = if ($Tcg) { 'tcg' } elseif ($IrqOn) { 'whpx,kernel-irqchip=on' } else { 'whpx,kernel-irqchip=off' }  # off: every CR8/IRQL write exits to QEMU (very slow)
$serial = if ($KdPipe) { "tcp:127.0.0.1:$(5555 + $Inst),server,nowait" } else { "file:$root\vm\ser_q$Inst.log" }
$a = @('-M', 'q35', '-m', "$Mem", '-smp', "$Smp", '-accel', $accel, '-cpu', $Cpu,
       '-drive', "file=$Disk,format=$fmt,if=none,id=d0", '-device', 'ide-hd,drive=d0,bus=ide.0',
       '-serial', $serial, '-serial', "tcp:127.0.0.1:$(6666 + $Inst),server,nowait", <# COM2: w7agent (tools\agent.py) #> '-D', "$root\vm\qemu$Inst.log", '-d', 'cpu_reset,guest_errors',
       '-qmp', "tcp:127.0.0.1:$(4444 + $Inst),server,nowait", '-gdb', "tcp:127.0.0.1:$(1234 + $Inst)",
       '-name', "Win7-2026-QEMU-$Inst", '-no-reboot', '-boot', 'c')
if ($Snapshot) { $a += '-snapshot' }
if ($Uefi) { $a += '-drive', "if=pflash,format=raw,readonly=on,file=$root\vm\edk2-x86_64-code.fd" }  # copy of qemu\share\edk2-x86_64-code.fd (no spaces: Start-Process splits arguments)
if ($Paused) { $a += '-S' }
$a += $Extra
$p = Start-Process -FilePath 'C:\Program Files\qemu\qemu-system-x86_64.exe' -ArgumentList $a -PassThru -RedirectStandardError "$root\vm\qemu$Inst.stderr.txt"
try { $p.PriorityClass = 'BelowNormal' } catch {}
$p.Id | Set-Content $pidf
Start-Sleep 3
if ($p.HasExited) { "QEMU exited: $($p.ExitCode)"; Get-Content "$root\vm\qemu$Inst.stderr.txt" } else { "QEMU[$Inst] pid $($p.Id)" }
