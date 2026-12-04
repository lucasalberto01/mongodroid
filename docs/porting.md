# Port para outro aparelho

## 1. Coletar dados

Com ADB autorizado, anote o serial listado em `adb devices -l`. Rode a
coleta no Android e, se houver um recovery autorizado disponível, rode
novamente nele. No WSL, use `ADB=adb.exe` quando o ADB estiver no Windows.

```bash
ADB=adb.exe bash tools/collect-device.sh SERIAL
```

O relatório vai para `local/probes/`. `status.tsv` e os arquivos `.stderr`
ajudam a identificar comandos indisponíveis ou sem permissão. Propriedades
vazias devem ser tratadas como desconhecidas. Revise os arquivos antes
de compartilhar; guarde no perfil apenas os valores úteis ao port.

## 2. Traduzir o relatório e o firmware em um perfil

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

O build atual ainda usa o fluxo Android boot com kernel e DTB separados,
toolchain ARM32, framebuffer e um backend Wi-Fi Qualcomm WCNSS/WEXT.
Um alvo com outro formato, ABI ou driver exige adaptar essa etapa ou
serviço. Registre isso no perfil antes de tratar o alvo como suportado.

## 3. Validar

Valide primeiro a imagem e os arquivos do ramdisk. No aparelho, registre
separadamente boot, tela, toque, armazenamento persistente, USB e Wi-Fi.
Marque o que ainda não funcionou ou não foi testado.
