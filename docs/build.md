# Build do Mongodroid

Para o setup automático, use Ubuntu **x86-64**, nativo ou no WSL.
Use caminhos sem espaços para o clone, `local/` e as ferramentas;
a pasta da ROM pode ter espaços. Execute os comandos na raiz do clone.
O perfil padrão é `samsung/sm-a015m`; os insumos stock estão descritos no
[perfil do A01](../devices/samsung/sm-a015m/README.md).

## Da ROM original à imagem

Em uma instalação nova, conecte-se à internet e instale as dependências:

```bash
sudo apt update
sudo apt install build-essential git curl python3 lz4 e2fsprogs file util-linux ca-certificates
```

Reserve vários gigabytes livres no volume de `local/` para extrair `super.img`.

No PowerShell, na raiz do repositório:

```powershell
.\make.ps1
# Ou indique a pasta que contém os dois arquivos:
.\make.ps1 build -RomDir "C:\Downloads\Firmware A01"
```

Sem o argumento, o primeiro comando abre um seletor se faltarem os insumos
da ROM. Selecione juntos `AP_A015MUBS5CWI3_*.tar.md5` e
`BL_A015MUBS5CWI3_*.tar.md5`. O setup baixa as dependências, extrai boot,
kernel, DTB, Vendor, firmware Wi-Fi e firmware GPU em `local/`, depois o build
gera a imagem validada e os TARs Odin em `artifacts/`. O firmware original não é
modificado. Rode `.\make.ps1 setup` se quiser só preparar os insumos. O fluxo
de extração e os hashes GPU estão em [GPU/KGSL](gpu-kgsl.md).

No Linux/WSL, para o mesmo fluxo em um comando:

```bash
make build ROM_DIR="/caminho/para/Firmware A01"
```

Os builds seguintes reaproveitam `local/`. Se o cache GPU padrão estiver
incompleto ou corrompido, repita o comando com a ROM original para repará-lo.

## Dependências

Para preparar as dependências manualmente, no host tenha Bash, Python 3, Git, make, curl, file, tar, gzip, lz4,
e2fsprogs (`debugfs`) e um bundle de certificados CA. O build baixa e
verifica por SHA-256 os headers stb, a fonte e o curl do aparelho.

Prepare `local/tools/`, ou use `HELLO_TOOLS` para apontar para outro diretório:

| Caminho em `local/tools/` | Dependência de referência e variável de ajuste |
| --- | --- |
| `arm-gcc/bin/real-arm-linux-androideabi-gcc` | [GCC ARM do LineageOS](https://github.com/LineageOS/android_prebuilts_gcc_linux-x86_arm_arm-linux-androideabi-4.9), revisão `111258a10e017f067b27e6cfcea7619d753f3309`; `ARM_GCC` |
| `musl-arm/` | [musl 1.2.5](https://musl.libc.org/releases/), ARM32 estática soft-float; `MUSL_ARM_PREFIX` |
| `quickjs/` | [QuickJS](https://github.com/bellard/quickjs), revisão `1febd3c32a91a246a452428b33020a4a5ebc2c21`; `QUICKJS_DIR` |
| `mkbootimg/` | [AOSP mkbootimg](https://android.googlesource.com/platform/system/tools/mkbootimg), revisão `d2bb0af5ba6d3198a3e99529c97eda1be0b5a093`; `MKBOOTIMG_DIR` |
| `wpa_supplicant-2.11/` | [Fontes do wpa_supplicant 2.11](https://w1.fi/releases/); `WPA_SOURCE_DIR` |
| `arm-linux-headers/usr/arm-linux-gnueabihf/include/` | Headers Linux ARM; a bancada usava o pacote `linux-libc-dev-armhf-cross` `7.0.0-13.13cross1`; `WPA_LINUX_HEADERS` |
| `busybox-armv7l` | [BusyBox multiarch 1.31.0](https://busybox.net/downloads/binaries/), build estático ARMv7 musl com `udhcpc`; `WIFI_BUSYBOX` |
| `doomgeneric/` | Baixado pelo build do Doom, que usa a revisão fixa em `apps/doom/build.sh`; `DOOMGENERIC_DIR` |

Para construir a musl, a configuração da bancada foi `--target=arm-linux
--disable-shared --prefix=<caminho-absoluto>/local/tools/musl-arm`, com
`CC` apontando para `real-arm-linux-androideabi-gcc`, `AR` e `RANLIB`
para os binários ARM da mesma toolchain, e `CFLAGS=-mfloat-abi=soft`.
Compile e instale com `make` e `make install`.

## Imagem completa

```bash
make build
make test
make clean
```

`make` também roda o build. `make test` valida a imagem já gerada,
sem recompilar nem conectar um aparelho. `make clean` apaga `artifacts/`
por inteiro, incluindo cache de downloads, imagens antigas e TARs.
Também remove `logs/` na raiz e os pacotes gerados em `apps/`. Os insumos
em `local/` são preservados.
Para recomeçar do zero, use `make clean-setup` (ou `.\make.ps1 clean-setup`
no PowerShell). Ele faz a limpeza normal e apaga também `local/`, incluindo
as dependências baixadas, os insumos extraídos e os relatórios de coleta.
Guarde os pacotes originais da ROM fora de `local/`: o próximo setup
precisará deles novamente.
Para selecionar outro perfil, use `HELLO_DEVICE=<fabricante>/<modelo> make build`.

No PowerShell, use `.\make.ps1 test` e `.\make.ps1 clean` para os
outros alvos.

A saída fica em `artifacts/mongodroid-a01.img`; os `.hlapp` intermediários
ficam em `artifacts/apps/`. A verificação desempacota a imagem, compara
kernel, DTB e ramdisk byte a byte. No A01 também exige os seis hashes de
firmware, o nó KGSL `236:0` e o app **KGSL Circle**.
Para o A01, tanto o PowerShell quanto `make build` atualizam os dois
TARs Odin após validar a imagem. Informe `ROM_DIR` quando ainda precisar
preparar ou reparar os insumos.

Para colocar o Galaxy A01 em Download Mode e carregar o TAR correto no
campo **AP**, siga o [guia do Odin para o A01](../devices/samsung/sm-a015m/README.md#entrar-no-download-mode).

Veja também [build individual dos apps](apps.md) e [port para outro aparelho](porting.md).
