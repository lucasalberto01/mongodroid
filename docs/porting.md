# Port para outro aparelho

O seletor Samsung aceita arquivos AP e BL de qualquer revisão e identifica
o perfil pelo código de firmware declarado em `samsung_firmware` no
`profile.sh`. A ROM só segue para extração e build quando existe um perfil
correspondente. Hoje o único perfil validado é o `SM-A015M` na revisão
`A015MUBS5CWI3`; adicionar outro Samsung exige coletar os dados abaixo e
preparar o perfil e sua receita de extração.

## Passo a passo no PowerShell

O exemplo abaixo usa o **Galaxy A01 Core SM-A013M**. Troque o modelo e
o caminho da ROM se estiver trabalhando com outro aparelho.

### 1. Prepare as ferramentas e confira a conexão

Abra o PowerShell, conecte o aparelho ligado e autorize a depuração USB:

```powershell
Set-Location C:\A01\mongodroid
adb.exe devices -l
```

O aparelho precisa aparecer como `device`. Veja os demais
[pré-requisitos do WSL](build.md). Se `local\tools\mkbootimg` ainda não
existir, prepare só essa ferramenta, sem rodar o setup do A01:

```powershell
wsl.exe -e mkdir -p local/tools
wsl.exe -e git clone https://github.com/LineageOS/android_system_tools_mkbootimg.git local/tools/mkbootimg
wsl.exe -e git -C local/tools/mkbootimg checkout --detach d2bb0af5ba6d3198a3e99529c97eda1be0b5a093
```

### 2. Rode o pré-porting e abra o relatório

```powershell
.\make.ps1 pre-porting
```

Na janela, selecione juntos o **AP e o BL da mesma revisão**. Se preferir
informar a pasta, use este comando **no lugar do anterior**:

```powershell
.\make.ps1 pre-porting -RomDir "C:\A01\stock-A01Core"
```

Se houver mais de um aparelho conectado, acrescente `-Serial SERIAL`
com o valor listado pelo ADB. Abra a pasta de relatórios:

```powershell
explorer.exe .\local\probes
```

Na pasta `pre-porting-*` criada pelo comando, confira `resumo.txt`,
`boot-header.txt` e `device\identity.txt`. O kernel e o DTB ficam em
`boot-unpacked\`. A coleta funciona sem perfil de build e não grava no aparelho.

### 3. Revise o perfil gerado

O pré-porting cria `profile-draft\samsung\<modelo>\` dentro do relatório.
Ele preenche o modelo, a revisão, os nomes da imagem e do TAR, os parâmetros
de boot e os blocos de cache e userdata quando identificados. Abra
`REVIEW.md` para ver as pendências. Revise o rascunho antes de incorporá-lo
em `devices/`, conforme a [referência técnica abaixo](#referência-técnica-do-perfil).
**O perfil do A01 Core ainda não existe**: enquanto ele não estiver pronto,
o build retornará `sem perfil de build`. Não use o perfil `SM-A015M` no Core.

### 4. Compile, valide e encontre o TAR

Com o perfil implementado e os arquivos AP e BL na pasta indicada:

```powershell
.\make.ps1 build -RomDir "C:\A01\stock-A01Core"
wsl.exe -e env HELLO_DEVICE=samsung/sm-a013m make test
Get-ChildItem .\artifacts -Filter '*_AP.tar'
```

O primeiro comando prepara os insumos, compila o ramdisk, usa
`mkbootimg.py` para montar a imagem, valida e gera o TAR. O segundo repete
a validação sem recompilar, selecionando explicitamente o Core. Confira
na listagem o TAR do **modelo e da revisão do perfil**.

### 5. Grave e teste

Com o TAR do seu aparelho validado, siga as instruções de Download Mode e
gravação **do perfil correspondente**. Para o A01 de referência, há um
[guia do Odin](../devices/samsung/sm-a015m/README.md#entrar-no-download-mode).
No Odin, o TAR gerado pelo projeto vai em **AP**; deixe **BL**, **CP** e
**CSC** vazios. No primeiro boot, registre tela, toque, armazenamento,
USB e Wi-Fi separadamente.

### Limpar e repetir

```powershell
.\make.ps1 clean          # Apaga artefatos e logs; mantém local/
.\make.ps1 clean-setup    # Apaga também local/, inclusive os relatórios
```

Escolha um dos comandos. Antes de `clean-setup`, copie os relatórios que
quiser manter para fora de `local/`. Guarde a ROM original fora dessa pasta.

## Comandos opcionais no WSL

```bash
# Pré-porting completo:
bash tools/pre-porting.sh /mnt/c/A01/stock-A01Core

# Só a coleta ADB:
adb.exe devices -l
adb.exe -s SERIAL shell getprop ro.product.model
ADB=adb.exe bash tools/collect-device.sh SERIAL
```

O relatório vai para `local/probes/`. `status.tsv` e os arquivos `.stderr`
ajudam a identificar comandos indisponíveis ou sem permissão. Propriedades
vazias devem ser tratadas como desconhecidas. Revise os arquivos antes
de compartilhar; guarde no perfil apenas os valores úteis ao port.

## Referência técnica do perfil

| Fonte | O que entra no perfil |
| --- | --- |
| Identidade do Android e do kernel | Modelo e firmware exatos, arquitetura, ABI e toolchain |
| Imagens stock e mapa de partições | Kernel e DTB correspondentes, cabeçalho de boot, offsets, topologia de partições e requisitos de assinatura/AVB |
| Framebuffer, input e brilho | Resolução e layout de fallback, eventos e eixos do touch, caminho de backlight |
| Montagens, UDC e módulos | Partições e filesystems, controlador USB, módulos e arquivos de firmware necessários |

Crie `devices/<fabricante>/<modelo>/`, usando o A01 como exemplo. Coloque
os valores de empacotamento e a lista de apps em `profile.sh`, os valores
de hardware usados pelo código em `device.h` e o inventário stock de
Wi-Fi em `wifi-files.json`. Use `HELLO_DEVICE=<fabricante>/<modelo>` no
build e preencha `local/<fabricante>/<modelo>/` com os insumos.

Para criar o perfil do A01 Core, comece pela ROM stock: inventarie o AP
e o BL, extraia o boot original e confira cabeçalho, kernel, DTB e
partições antes de preencher `devices/samsung/sm-a013m/profile.sh` e
`device.h`. Adicione um `setup-rom.sh` do próprio perfil para que o
comando com `-RomDir` consiga preparar e verificar os insumos em
`local/samsung/sm-a013m/`. Use o relatório do aparelho para confirmar
tela, toque, partições, USB e Wi-Fi; não reaproveite os offsets, os
caminhos de bloco ou a receita WCNSS do A01 sem verificar.

O build atual ainda usa o fluxo Android boot com kernel e DTB separados,
toolchain ARM32, framebuffer e um backend Wi-Fi Qualcomm WCNSS/WEXT.
Um alvo com outro formato, ABI ou driver exige adaptar essa etapa ou
serviço. Registre isso no perfil antes de tratar o alvo como suportado.
