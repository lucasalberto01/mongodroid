param(
    [Parameter(Mandatory = $true)]
    [string]$Port,
    
    [Parameter(Mandatory = $true)]
    [string]$App
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path $App)) {
    Write-Error "App file not found: $App"
    exit 1
}

$fileSize = (Get-Item $App).Length
if ($fileSize -lt 1 -or $fileSize -gt 33554432) {
    throw 'App package must be between 1 byte and 32 MiB.'
}
$bytes = [System.IO.File]::ReadAllBytes($App)

Write-Host "Installing app: $(Split-Path -Leaf $App) ($fileSize bytes)"

$serial = [System.IO.Ports.SerialPort]::new($Port, 115200)
$serial.DtrEnable = $true
$serial.RtsEnable = $true
$serial.ReadTimeout = 5000
$serial.WriteTimeout = 5000

try {
    $serial.Open()
    $serial.DiscardInBuffer()
    
    # Send push-app command with size
    $serial.WriteLine("push-app $fileSize")
    
    # Wait for READY
    $response = $serial.ReadLine().Trim()
    if ($response -ne 'READY') {
        Write-Error "Device rejected upload: $response"
        exit 1
    }
    
    Write-Host 'Uploading...'
    $chunkSize = 65536
    for ($offset = 0; $offset -lt $bytes.Length; $offset += $chunkSize) {
        $serial.Write($bytes, $offset, [Math]::Min($chunkSize, $bytes.Length - $offset))
    }
    
    # Wait for result
    $response = $serial.ReadLine().Trim()
    
    if ($response -eq 'OK app installed') {
        Write-Host 'App installed successfully'
    } else {
        Write-Error "Installation failed: $response"
        exit 1
    }
    
} finally {
    $serial.Dispose()
}
