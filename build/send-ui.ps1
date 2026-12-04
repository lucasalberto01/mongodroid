param(
    [Parameter(Mandatory = $true)][string]$Port,
    [string]$Path,
    [switch]$Reload
)

$ErrorActionPreference = 'Stop'
if ($Path) {
    $bytes = [System.IO.File]::ReadAllBytes((Get-Item -LiteralPath $Path).FullName)
} else {
    $ui = Join-Path $PSScriptRoot '../src/ui'
    $bundle = [System.IO.MemoryStream]::new()
    try {
        foreach ($source in (Get-Content -LiteralPath (Join-Path $ui 'sources.txt'))) {
            $source = $source.Trim()
            if (!$source) { continue }
            if ($bundle.Length) { $bundle.WriteByte(10) }
            $part = [System.IO.File]::ReadAllBytes((Join-Path $ui $source))
            $bundle.Write($part, 0, $part.Length)
        }
        $bytes = $bundle.ToArray()
    } finally {
        $bundle.Dispose()
    }
}
if ($bytes.Length -lt 1 -or $bytes.Length -gt 131072) {
    throw 'O JavaScript precisa ter entre 1 e 131072 bytes.'
}
$serial = [System.IO.Ports.SerialPort]::new($Port, 115200)
$serial.NewLine = "`n"
$serial.ReadTimeout = 8000
$serial.WriteTimeout = 5000
$serial.DtrEnable = $true
$serial.RtsEnable = $true
try {
    $serial.Open()
    $serial.WriteLine("push-ui $($bytes.Length)")
    $reply = $serial.ReadLine().Trim()
    if ($reply -ne 'READY') { throw "Upload recusado: $reply" }
    $serial.Write($bytes, 0, $bytes.Length)
    $reply = $serial.ReadLine().Trim()
    if ($reply -ne 'OK UI staged') { throw "Upload falhou: $reply" }
    if (-not $Reload) {
        'Interface recebida. No A01, abra ABOUT e toque em RELOAD UI.'
        return
    }
    $serial.WriteLine('reload-ui')
    $reply = $serial.ReadLine().Trim()
    if ($reply -ne 'OK UI applied') { throw "Reload falhou: $reply" }
    'Interface aplicada no A01.'
} finally {
    $serial.Dispose()
}
