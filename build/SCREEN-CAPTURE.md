# Inspecionar a tela do A01

No Windows, com o Mongodroid iniciado e a tela ligada, execute na raiz deste repositório:

```powershell
.\build\capture-screen.ps1 -Port COM16
```

O script usa a serial para simular Power + Volume Baixo no `qpnp_pon` do A01.
Ele espera por um PNG novo em `/home/Screenshots/` e baixa esse arquivo pela
serial. A última linha da saída é o caminho local. Use `-OutputPath` para
escolher outro destino. Cada chamada também deixa uma captura no aparelho.

Para inspecionar a imagem como agente, abra o caminho retornado com a
ferramenta `read`. Se o leitor não decodificar o PNG, gere uma prévia JPEG
local e abra o JPEG:

```powershell
Add-Type -AssemblyName System.Drawing
$png = Join-Path $env:LOCALAPPDATA 'Temp/opencode/mongodroid-a01-screen.png'
$image = [Drawing.Image]::FromFile($png)
try {
    $preview = [Drawing.Bitmap]::new($image, 360, 760)
    try {
        $preview.Save([IO.Path]::ChangeExtension($png, 'jpg'), [Drawing.Imaging.ImageFormat]::Jpeg)
    } finally { $preview.Dispose() }
} finally { $image.Dispose() }
```

O print registra o quadro antes de exibir o toast. Use a captura para
verificar o conteúdo da tela; ela não comprova a aparência do próprio toast.
