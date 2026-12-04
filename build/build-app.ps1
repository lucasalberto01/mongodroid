param(
    [Parameter(Mandatory = $true)]
    [string]$AppPath,
    
    [string]$OutputDir = "."
)

$ErrorActionPreference = "Stop"

# Validate app directory
if (-not (Test-Path $AppPath)) {
    Write-Error "App directory not found: $AppPath"
    exit 1
}

$manifestPath = Join-Path $AppPath "manifest.json"
if (-not (Test-Path $manifestPath)) {
    Write-Error "manifest.json not found in $AppPath"
    exit 1
}

# Read manifest
$manifest = Get-Content $manifestPath | ConvertFrom-Json
$appId = $manifest.id
$appName = $manifest.name

Write-Host "Building app: $appName ($appId)"

# Get all files in app directory
$files = Get-ChildItem -Path $AppPath -File | Where-Object { $_.Name -ne ".DS_Store" }

# Create output filename
$outputFile = Join-Path $OutputDir "$appId.hlapp"

# Create TAR file manually (POSIX ustar format)
# TAR header is 512 bytes, each file block is 512 bytes (padded)

$tarData = [System.Collections.Generic.List[byte]]::new()

function Add-TarHeader {
    param(
        [string]$Name,
        [int]$Size,
        [byte[]]$Content
    )
    
    $header = [byte[]]::new(512)
    $encoding = [System.Text.Encoding]::ASCII
    
    # Name (0-99)
    $nameBytes = $encoding.GetBytes($Name)
    [Array]::Copy($nameBytes, 0, $header, 0, [Math]::Min($nameBytes.Length, 100))
    
    # Mode (100-107) - "0000644\0"
    $modeBytes = $encoding.GetBytes("0000644`0")
    [Array]::Copy($modeBytes, 0, $header, 100, 8)
    
    # UID (108-115) - "0001000\0"
    $uidBytes = $encoding.GetBytes("0001000`0")
    [Array]::Copy($uidBytes, 0, $header, 108, 8)
    
    # GID (116-123) - "0001000\0"
    $gidBytes = $encoding.GetBytes("0001000`0")
    [Array]::Copy($gidBytes, 0, $header, 116, 8)
    
    # Size (124-135) - octal size
    $sizeOctal = [Convert]::ToString($Size, 8).PadLeft(11, '0') + "`0"
    $sizeBytes = $encoding.GetBytes($sizeOctal)
    [Array]::Copy($sizeBytes, 0, $header, 124, 12)
    
    # Mtime (136-147) - "00000000000\0"
    $mtimeBytes = $encoding.GetBytes("00000000000`0")
    [Array]::Copy($mtimeBytes, 0, $header, 136, 12)
    
    # Checksum placeholder (148-155) - "        " (8 spaces)
    $checksumPlaceholder = $encoding.GetBytes("        ")
    [Array]::Copy($checksumPlaceholder, 0, $header, 148, 8)
    
    # Type flag (156) - '0' for regular file
    $header[156] = 0x30  # '0'
    
    # Magic (257-262) - "ustar\0"
    $magicBytes = $encoding.GetBytes("ustar`0")
    [Array]::Copy($magicBytes, 0, $header, 257, 6)
    
    # Version (263-264) - "00"
    $versionBytes = $encoding.GetBytes("00")
    [Array]::Copy($versionBytes, 0, $header, 263, 2)
    
    # Calculate checksum
    $checksum = 0
    foreach ($byte in $header) {
        $checksum += $byte
    }
    
    # Write checksum (148-155) - octal checksum + null + space
    $checksumOctal = [Convert]::ToString($checksum, 8).PadLeft(6, '0') + "`0 "
    $checksumBytes = $encoding.GetBytes($checksumOctal)
    [Array]::Copy($checksumBytes, 0, $header, 148, 8)
    
    # Add header to TAR
    $tarData.AddRange($header)
    
    # Add file content
    $tarData.AddRange($Content)
    
    # Pad to 512 bytes
    $padding = 512 - ($Content.Length % 512)
    if ($padding -lt 512) {
        $tarData.AddRange([byte[]]::new($padding))
    }
}

# Add each file
foreach ($file in $files) {
    $content = [System.IO.File]::ReadAllBytes($file.FullName)
    Add-TarHeader -Name $file.Name -Size $content.Length -Content $content
    Write-Host "  Added: $($file.Name) ($($content.Length) bytes)"
}

# Add two 512-byte blocks of zeros (end of archive)
$tarData.AddRange([byte[]]::new(1024))

# Write TAR file
[System.IO.File]::WriteAllBytes($outputFile, $tarData.ToArray())

Write-Host "Created: $outputFile ($($tarData.Count) bytes)"
Write-Host ""
Write-Host "Install with:"
Write-Host "  .\build\install-app.ps1 -Port COM12 -App $outputFile"
