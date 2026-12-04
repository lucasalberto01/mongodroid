param(
    [string]$Port = 'COM16',
    [string]$OutputPath = (Join-Path $env:LOCALAPPDATA 'Temp/opencode/mongodroid-a01-screen.png'),
    [switch]$Latest
)

$ErrorActionPreference = 'Stop'
$serial = [IO.Ports.SerialPort]::new($Port, 115200)
$serial.NewLine = "`n"
$serial.DtrEnable = $true
$serial.RtsEnable = $true
$serial.ReadTimeout = 15000

function Invoke-Hello([string]$Command) {
    $serial.WriteLine("exec $Command")
    while ($true) {
        $line = $serial.ReadLine().Trim()
        if ($line -eq 'OK 0') { return }
        if ($line -match '^(OK|ERR)\b') { throw "Serial: $line" }
        if ($line) { $line }
    }
}

try {
    $serial.Open()
    # ARM32 input_event: dois timestamps de 32 bits, tipo, código e valor.
    $press = '\000\000\000\000\000\000\000\000\001\000\162\000\001\000\000\000\000\000\000\000\000\000\000\000\001\000\164\000\001\000\000\000'
    $release = '\000\000\000\000\000\000\000\000\001\000\164\000\000\000\000\000\000\000\000\000\000\000\000\000\001\000\162\000\000\000\000\000'
    $sync = '\000' * 16
    $listLatest = 'busybox ls -t /home/Screenshots/*.png 2>/dev/null | busybox head -n 1'
    $previous = [string](Invoke-Hello $listLatest)
    $capture = $previous
    if (!$Latest) {
        Invoke-Hello "busybox grep -qx qpnp_pon /sys/class/input/event0/device/name && { printf '$press$sync'; busybox sleep 1; printf '$release$sync'; } > /dev/input/event0" | Out-Null
        for ($attempt = 0; $attempt -lt 10; $attempt++) {
            $capture = [string](Invoke-Hello $listLatest)
            if ($capture -and $capture -ne $previous) { break }
            Start-Sleep -Milliseconds 300
        }
    }
    if ($capture -notmatch '^/home/Screenshots/[0-9_-]+\.png$' -or (!$Latest -and $capture -eq $previous)) {
        throw 'Nenhuma captura nova. Verifique se a tela do Mongodroid está ligada.'
    }

    $length = [int](Invoke-Hello "busybox stat -c %s '$capture'")
    $bytes = [byte[]]::new($length)
    $blockSize = 1024
    for ($offset = 0; $offset -lt $length; $offset += $blockSize) {
        $block = [int]($offset / $blockSize)
        $encoded = Invoke-Hello "busybox dd if='$capture' bs=$blockSize skip=$block count=1 2>/dev/null | busybox base64"
        $part = [Convert]::FromBase64String(($encoded -join ''))
        if ($part.Length -ne [Math]::Min($blockSize, $length - $offset)) {
            throw "A serial retornou um bloco incompleto: $block."
        }
        [Array]::Copy($part, 0, $bytes, $offset, $part.Length)
    }
    if ($bytes.Length -lt 24 -or [BitConverter]::ToString($bytes, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') {
        throw 'A serial não retornou um PNG válido.'
    }
    $destination = [IO.Path]::GetFullPath($OutputPath)
    [IO.File]::WriteAllBytes($destination, $bytes)
    Write-Output $destination
} finally {
    $serial.Dispose()
}
