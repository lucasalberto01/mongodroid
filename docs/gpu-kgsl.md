# Adreno 505 / KGSL no Galaxy A01

Este documento registra a extração reproduzível do firmware GPU stock, a inclusão
no ramdisk e o teste visual do KGSL no Galaxy A01 **SM-A015M**, ROM
**A015MUBS5CWI3 (Android 12)**.

## Pré-requisitos e arquivos locais

Siga os [pré-requisitos do build](build.md) para preparar o host.

A ROM e os firmwares Samsung são insumos locais; **não os adicione ao GitHub**.
O repositório mantém somente o extrator, o manifesto de tamanhos/SHA-256, o
código do app e esta documentação. A preparação grava os binários em
`local/samsung/sm-a015m/gpu-fw/`; `local/`, `artifacts/` e `work/` são ignorados
pelo `.gitignore`.

Guarde os arquivos `AP_*.tar.md5` e `BL_*.tar.md5` fora do repositório, por
exemplo em `C:\A01\stock-A01`. O extrator não altera os TARs de origem.

## O que é extraído e de onde

| Arquivo no ramdisk | Origem na ROM stock | Tamanho | SHA-256 |
| --- | --- | ---: | --- |
| `a530_pm4.fw` | AP → `super.img.lz4` → `vendor.img:/firmware/a530_pm4.fw` | 19.652 | `a02c9be11787472d4ab0173ed8552afbde1f31b1e81bcd87adf1fcea97b6115f` |
| `a530_pfp.fw` | AP → `super.img.lz4` → `vendor.img:/firmware/a530_pfp.fw` | 17.108 | `072cbbb67eeb67689fd3ba2c11708e0778ae873b42d79cac030821e12fbcd126` |
| `a506_zap.mdt` | BL → `NON-HLOS.bin.lz4` → FAT16 `/IMAGE/A506_ZAP.MDT` | 6.684 | `8470ad725b0db9e9557493a8cff930814eaa57a0583a389991b87cc3d444e30b` |
| `a506_zap.b00` | BL → `NON-HLOS.bin.lz4` → FAT16 `/IMAGE/A506_ZAP.B00` | 148 | `d0e6fcea2c3d257b3b0474b64d833834f23f38daa60e6b7f96cdade9194454b7` |
| `a506_zap.b01` | BL → `NON-HLOS.bin.lz4` → FAT16 `/IMAGE/A506_ZAP.B01` | 6.536 | `e8ac947ae04a5497d14a513abf09f497a86085937875284c972803d452c0d7da` |
| `a506_zap.b02` | BL → `NON-HLOS.bin.lz4` → FAT16 `/IMAGE/A506_ZAP.B02` | 5.204 | `bc05e6547d719225792d1f10bb58df6d3c95b2181eefae46b18b143a9f58fc8f` |

Os nomes `a530_*` são os nomes que o driver Adreno 505 espera para o microcódigo
PM4/PFP. As versões stock verificadas nos arquivos são PM4 `0x005ff066` e PFP
`0x005ff114`. O driver busca o firmware de segurança pelo nome `a506_zap`.

## Extração automática da ROM original

### Windows + WSL (recomendado)

Com um diretório contendo exatamente um AP e um BL correspondentes à revisão
A015MUBS5CWI3:

```powershell
.\make.ps1 setup -RomDir "C:\A01\stock-A01"
```

Isso usa o fluxo já existente de preparação da ROM e inclui os firmwares GPU.
Para preparar os insumos **e construir** a imagem completa:

```powershell
.\make.ps1 build -RomDir "C:\A01\stock-A01"
```

Sem `-RomDir`, `make.ps1` abre um seletor de arquivos quando os insumos ainda
não estão prontos. Selecione juntos o AP e o BL da mesma revisão.

### Linux / WSL

```bash
make setup ROM_DIR="/caminho/para/stock-A01"
# Ou preparar, compilar e validar tudo:
make build ROM_DIR="/caminho/para/stock-A01"
```

O setup verifica que AP e BL são da revisão configurada, extrai o `vendor.img`
do AP e `NON-HLOS.bin` do BL para uma área temporária, chama o extrator abaixo
e instala somente os resultados em `local/samsung/sm-a015m/`. Os arquivos
intermediários da ROM ficam fora do Git. O `lpunpack` e o pacote `mtools` são
preparados em `local/tools/` pelo setup se estiverem ausentes; `debugfs`, `lz4`,
Python 3, Bash, `tar`, `git`, `curl` e as ferramentas de build também são
necessários no host.

## Extrator de partições GPU

`build/extract_gpu_firmware.py` lê um `vendor.img` ext4 e um
`NON-HLOS.bin` descomprimido. O `setup-rom.sh` chama esse script
automaticamente depois de extrair as duas imagens da ROM AP/BL.

Para repetir apenas a extração depois de já obter o `vendor.img`, descomprima o
`NON-HLOS.bin.lz4` do BL e execute:

```bash
inputs=local/samsung/sm-a015m
bl=/caminho/BL_A015MUBS5CWI3_....tar.md5
tar -xOf "$bl" NON-HLOS.bin.lz4 | lz4 -dc > "$inputs/NON-HLOS.bin"
python3 build/extract_gpu_firmware.py \
  --vendor-image "$inputs/vendor.img" \
  --non-hlos "$inputs/NON-HLOS.bin" \
  --output-dir "$inputs/gpu-fw"
```

O script usa `debugfs` para ler `/firmware/a530_*.fw` respeitando os extents do
ext4. Isso evita o defeito do extrator manual anterior, que interpretava os
extents como ponteiros de bloco e gerava blobs truncados/preenchidos com `FF`.
Para o firmware zap, ele percorre somente a estrutura FAT16 necessária,
seguindo a cadeia de clusters de `/IMAGE`; não depende de scripts nem código
proprietário Samsung.

Para validar novamente os arquivos locais contra o manifesto versionado:

```bash
python3 build/extract_gpu_firmware.py \
  --verify-dir local/samsung/sm-a015m/gpu-fw
```

O manifesto `devices/samsung/sm-a015m/gpu-firmware.json` contém apenas nomes,
origens, tamanhos e SHA-256. Se os arquivos não coincidirem exatamente com a
ROM esperada, o extrator e a build falham sem empacotar o conjunto incompleto.

## Build e verificações

O alvo `build` chama `build/build_all.sh`, que passa o diretório local
e o manifesto a `build/build_ramdisk.py`. A build valida todos os seis arquivos
antes de incluí-los em `/lib/firmware/` e inclui `/dev/kgsl-3d0` (major 236,
minor 0) no ramdisk. O app fonte está em `apps/kgsl-probe/`, mas o pacote tem ID
e nome **KGSL Circle**; esse ID novo evita substituir a cópia persistente antiga
`/home/apps/kgsl-probe.hlapp`.

Validação da imagem já construída:

```bash
bash build/verify_boot.sh
bash build/prepare_artifacts.sh
```

A primeira compara kernel, DTB e ramdisk byte a byte e exige os seis hashes,
o nó `236:0` e `apps/kgsl-circle.hlapp`. A segunda atualiza os TARs Odin.

## Instalação e teste no aparelho

1. Com o bootloader já desbloqueado, faça backup e siga o
   [guia para gravar pelo Odin](../devices/samsung/sm-a015m/README.md#entrar-no-download-mode).
2. Se você já usa TWRP, pode gravar a imagem bruta pelo ADB como alternativa.
   Confirme no recovery que a partição `boot` do seu SM-A015M aponta para
   `/dev/block/mmcblk0p62` antes de executar `dd`. Se usou Odin, pule esta etapa:

   ```powershell
   adb devices
   adb push artifacts/mongodroid-a01.img /tmp/mongodroid-boot.img
   adb shell "dd if=/tmp/mongodroid-boot.img of=/dev/block/mmcblk0p62 bs=4M && sync"
   adb reboot
   ```

3. Na tela inicial, abra o app **KGSL Circle**. O app consulta o dispositivo,
   envia pacotes PM4 `CP_MEM_WRITE` pelo KGSL e recebe um buffer RGBA de 256 × 256
   pixels. O compositor do Mongodroid apresenta esse buffer dentro da janela do
   app; o círculo não é rasterizado pela CPU.
4. Pelo serial USB, confirme o resultado:

   ```text
   apps
   exec /bin/busybox cat /tmp/kgsl-circle-app-result.txt
   exec /bin/busybox dmesg | /bin/busybox grep -iE "GPU PAGE FAULT|kgsl_iommu_fault|CP initialization failed|rbbm_status"
   ```

   Resultado esperado: `KGSL_APP_CIRCLE_OK width=256 height=256 pixels=<n>` com
   `n > 0`, e nenhuma falha de CP/IOMMU no trecho relevante do `dmesg`.

O teste validado nesta bancada reportou Adreno505v1, chip `0x05000500`, ioctl
KGSL de propriedade bem-sucedido e 2.384 pixels ciano gerados. O firmware zap
registrou `Brought out of reset`; não houve GPU page fault nem `CP initialization
failed to idle`.

### Capturas de tela

O serial não tem um comando `screenshot` dedicado. O Mongodroid salva PNG ao
pressionar **Power + Volume Down** juntos. As capturas ficam em
`/home/Screenshots/`; use `exec /bin/busybox ls -lt /home/Screenshots` para
localizar a mais recente. O comando serial `exec` também pode ler essa pasta.

## Arquivos que não devem ser commitados

Nunca adicione ao repositório:

- `AP_*.tar.md5`, `BL_*.tar.md5`, `NON-HLOS.bin`, `super.img` ou `vendor.img`;
- `local/samsung/sm-a015m/gpu-fw/*.fw`, `.mdt`, `.b00`, `.b01` ou `.b02`;
- imagens/TARs gerados em `artifacts/` ou arquivos de diagnóstico em `work/`.

Os diretórios `/local/`, `/artifacts/` e `/work/` estão ignorados pelo Git. Para
auditar antes de enviar mudanças:

```bash
git status --short
git check-ignore -v local/samsung/sm-a015m/gpu-fw/a530_pm4.fw work/non-hlos-for-test.bin
```
