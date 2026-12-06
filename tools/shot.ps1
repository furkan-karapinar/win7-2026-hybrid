param([string]$Out = 'vm\s1.png', [int]$Inst = 1)
# QMP screendump of QEMU instance -> PNG. Claude, 2026-11-27.
$root = (Resolve-Path "$PSScriptRoot\..").Path
$c = [Net.Sockets.TcpClient]::new('127.0.0.1', (4444 + $Inst)); $s = $c.GetStream()
$w = [IO.StreamWriter]::new($s); $w.AutoFlush = $true; $r = [IO.StreamReader]::new($s)
$r.ReadLine() | Out-Null; $w.WriteLine('{"execute":"qmp_capabilities"}'); $r.ReadLine() | Out-Null
$ppm = Join-Path $root "vm\shot$Inst.ppm"
$w.WriteLine('{"execute":"screendump","arguments":{"filename":"' + ($ppm -replace '\\', '\\') + '"}}'); $r.ReadLine() | Out-Null
$c.Close()
python -I -c "import sys;from PIL import Image;Image.open(sys.argv[1]).save(sys.argv[2])" $ppm (Join-Path $root $Out)

