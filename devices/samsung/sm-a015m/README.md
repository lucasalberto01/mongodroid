# Samsung Galaxy A01 SM-A015M

Port de referência do Mongodroid para o firmware `A015MUBS5CWI3`
(Android 12). Use as imagens stock dessa revisão.

## Preparar automaticamente

Rode `.\make.ps1` no PowerShell e selecione juntos o AP e o BL da ROM stock
`A015MUBS5CWI3`, ou use `.\make.ps1 build -RomDir "C:\caminho\da\ROM"`.
No Linux/WSL: `make build ROM_DIR="/caminho/da/ROM"`. Consulte o
[guia de build](../../../docs/build.md) para os requisitos do host.
O setup verifica por SHA-256 o BL, o boot stock e o `vendor.img` extraído
do AP. A imagem Vendor extraída direto da ROM tem hash diferente do dump
da bancada, listado abaixo.

## Preparar insumos manualmente

1. Obtenha o pacote stock para o modelo e revisão acima. Com `mkbootimg`
   preparado como no [guia de build](../../../docs/build.md), extraia o boot:

   ```bash
   bash devices/samsung/sm-a015m/extract-boot.sh /caminho/AP_A015MUBS5CWI3_....tar.md5
   ```

   O script confere o SHA-256 do `boot.img` e prepara `boot-unpacked/kernel`
   e `boot-unpacked/dtb` em `local/samsung/sm-a015m/`.
2. Coloque ali o `vendor.img` ext4 bruto da mesma versão, obtido da partição
   Vendor stock ou extraído da imagem `super` do AP. Para a segunda opção,
   extraia `super.img.lz4` do AP, descomprima com `lz4` e converta a imagem
   Android sparse para raw com `simg2img` se necessário. Use `lpunpack` para
   extrair a partição lógica `vendor` e confirme que a imagem é ext4. O dump da bancada
   (`vendor-original.img`) tem SHA-256
   `7986d3d6caf38b6699d594e33a757506ddefe624a6125fa1456a7bba6d90448c`.
   O build lê somente os arquivos listados em `wifi-files.json`.
3. Extraia os arquivos `wcnss.*` da imagem FAT `NON-HLOS.bin` do pacote
   **BL** da mesma versão. Os arquivos obtidos assim conferiram byte a
   byte com a cópia de `apnhlos` usada na bancada. Com `mtools` instalado,
   execute na raiz do repositório:

   ```bash
   inputs=local/samsung/sm-a015m
   mkdir -p "$inputs/wcnss"
   tar -xOf /caminho/BL_A015MUBS5CWI3_....tar.md5 NON-HLOS.bin.lz4 |
     lz4 -dc > "$inputs/NON-HLOS.bin"
   mcopy -i "$inputs/NON-HLOS.bin" '::/image/wcnss.*' "$inputs/wcnss/"
   ```

Se os insumos já estão em outro lugar, use `HELLO_INPUTS` para a pasta
base, ou `STOCK_BOOT_DIR`, `WIFI_VENDOR_IMAGE` e `WIFI_FIRMWARE_DIR` para
selecioná-los individualmente. O pacote Odin de restauração usa o
`boot.img` original na raiz de `HELLO_INPUTS`.

## Observações da bancada

- O fallback de vídeo é framebuffer de 720 × 1520, 32 bpp. O runtime
  consulta o kernel antes de usar a resolução do perfil.
- O brilho fica em `lcd-backlight`, e os fallbacks de userdata/cache são
  `mmcblk0p78` e `mmcblk0p75`; confira `device.h`.
- O controlador USB observado no recovery foi `msm_hsusb`.
- O Wi-Fi usa `pronto_wlan.ko` com firmware WCNSS; `wlan0` ativo indica
  driver carregado. A associação e o DHCP precisam ser verificados à parte.
- As imagens experimentais de TWRP e os logs brutos são registros da
  bancada. O build do Mongodroid usa kernel e DTB stock.
