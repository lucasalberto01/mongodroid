param(
    [ValidateSet('build', 'setup', 'test', 'clean', 'clean-setup', 'pre-porting')]
    [string]$Target = 'build',
    [string]$RomDir,
    [string]$Serial
)

$ErrorActionPreference = 'Stop'

function Convert-ToWslPath {
    param([string]$Path)
    $resolved = (Resolve-Path -LiteralPath $Path).ProviderPath
    $converted = & wsl.exe -e wslpath -a -u ($resolved.Replace('\', '/'))
    if ($LASTEXITCODE -ne 0) {
        throw "Não foi possível converter o caminho para o WSL: $Path"
    }
    return $converted
}

function Select-RomFiles {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    try {
        $dialog.Title = 'Selecione os arquivos AP e BL da ROM Samsung (Ctrl+clique)'
        $dialog.Filter = 'Firmware Samsung (*.tar.md5)|*.tar.md5'
        $dialog.Multiselect = $true
        if ($dialog.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) {
            return
        }
        $ap = @($dialog.FileNames | Where-Object { (Split-Path -Leaf $_) -like 'AP_*.tar.md5' })
        $bl = @($dialog.FileNames | Where-Object { (Split-Path -Leaf $_) -like 'BL_*.tar.md5' })
        if ($dialog.FileNames.Count -ne 2 -or $ap.Count -ne 1 -or $bl.Count -ne 1) {
            throw 'Selecione um arquivo AP e um BL da mesma ROM Samsung.'
        }
        Convert-ToWslPath $ap[0]
        Convert-ToWslPath $bl[0]
    } finally {
        $dialog.Dispose()
    }
}

if ($RomDir) {
    if ($Target -notin @('build', 'setup', 'pre-porting')) {
        throw '-RomDir só pode ser usado com build, setup ou pre-porting.'
    }
    $romPath = Convert-ToWslPath $RomDir
}

Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Target -eq 'pre-porting') {
        $romArgs = if ($RomDir) { $romPath } else { Select-RomFiles }
        if (-not $romArgs) {
            Write-Host 'Seleção da ROM cancelada.'
            exit 1
        }
        $probeArgs = @($romArgs)
        if ($Serial) {
            $probeArgs = @('--serial', $Serial) + $probeArgs
        }
        & wsl.exe -e bash tools/pre-porting.sh @probeArgs
        exit $LASTEXITCODE
    }
    if ($Target -in @('build', 'setup')) {
        $romArgs = @()
        if ($RomDir) {
            $romArgs = @($romPath)
        } else {
            & wsl.exe -e bash build/setup.sh --check-rom
            if ($LASTEXITCODE -eq 3) {
                $romArgs = @(Select-RomFiles)
                if ($romArgs.Count -eq 0) {
                    Write-Host 'Seleção da ROM cancelada.'
                    exit 1
                }
            } elseif ($LASTEXITCODE -ne 0) {
                exit $LASTEXITCODE
            }
        }
        if ($Target -eq 'build') {
            $romArgs = @('--build') + $romArgs
        }
        & wsl.exe -e bash build/setup.sh @romArgs
        exit $LASTEXITCODE
    }
    & wsl.exe -e make $Target
    $status = $LASTEXITCODE
} finally {
    Pop-Location
}
exit $status
