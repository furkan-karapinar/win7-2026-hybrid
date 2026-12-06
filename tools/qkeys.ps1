# N18 Faz C.8: send a key combination to the QEMU guest over QMP (port 4444+Inst), e.g.
#   .\tools\qkeys.ps1 -Inst 1 -Keys ctrl,alt,delete      (QEMU qcode names; pressed together)
param([int]$Inst = 1, [Parameter(Mandatory)][string[]]$Keys)
$c = [Net.Sockets.TcpClient]::new('127.0.0.1', 4444 + $Inst)
$s = $c.GetStream(); $r = [IO.StreamReader]::new($s); $w = [IO.StreamWriter]::new($s); $w.AutoFlush = $true
[void]$r.ReadLine()                                         # greeting
$w.WriteLine('{"execute":"qmp_capabilities"}'); [void]$r.ReadLine()
$k = ($Keys | % { '{"type":"qcode","data":"' + $_ + '"}' }) -join ','
$w.WriteLine('{"execute":"send-key","arguments":{"keys":[' + $k + ']}}')
$r.ReadLine()
$c.Close()
