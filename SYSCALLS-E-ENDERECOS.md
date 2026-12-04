# Mongodroid no A01 — syscalls, ioctls e endereços

> A tabela de chamadas diretas descreve a versão freestanding anterior. O init atual usa wrappers da musl estática, com `errno` e `MAP_FAILED`. O reinício com destino `"recovery"` ainda usa `syscall(SYS_reboot, ...)`, agora pelo wrapper da musl. Os códigos ioctl e o layout de boot continuam aplicáveis.

O [`src/init.c`](src/init.c) é o ponto de entrada do `/init` (PID 1), em **ARM32**, sobre o kernel Samsung **AArch64**. O kernel aceita programas ARM32 pelo modo de compatibilidade. O binário atual é ligado estaticamente com musl; alguns serviços usam syscalls diretamente.

## Da instrução `svc` à syscall

No Linux ARM EABI, `r7` recebe o número da syscall, `r0` a `r5` recebem até seis argumentos em ordem, e `svc #0` transfere o controle ao kernel. O retorno vem em `r0`. Os wrappers `syscall1`, `syscall2`, `syscall3`, `syscall5` e `syscall6` indicam quantos registradores de argumentos são preenchidos. Os números abaixo são da ABI **ARM32**, não da ABI nativa AArch64.

| Nº | Syscall | Argumentos e uso no projeto |
|---:|---|---|
| 1 | `exit` | `status`. Último recurso em `_start`; normalmente o PID 1 fica no loop e nunca chega aqui. Encerrar o PID 1 pode causar panic. |
| 3 | `read` | `fd, buffer, tamanho`. Lê eventos do touchscreen. O código repete a leitura em `-EINTR` (`-4`). |
| 4 | `write` | `fd, buffer, tamanho`. Escreve no log do kernel e em atributos de `/proc` e `/sys`. Não é usado para desenhar os pixels. |
| 5 | `open` | `caminho, flags, modo`. Abre `/dev/kmsg`, `/dev/fb0`, eventos de input e arquivos de controle. Flags: `0` somente leitura, `1` somente escrita, `2` leitura/escrita. Sem criar arquivo, o modo `0` não é usado. |
| 6 | `close` | `fd`. Fecha o descritor de arquivo; só o primeiro argumento importa, mesmo onde o código usa `syscall3`. |
| 19 | `lseek` | `fd, offset, origem`. A constante está declarada, mas a Hello UI não usa essa syscall. |
| 21 | `mount` | `fonte, destino, tipo, flags, dados`. Monta `proc`, `sysfs` e `devtmpfs` em `/proc`, `/sys` e `/dev`, respectivamente; os dois últimos argumentos são zero no projeto. |
| 36 | `sync` | Sem argumentos. Solicita que o kernel descarregue escritas pendentes antes de uma ação de energia; o `0` do wrapper é ignorado. |
| 54 | `ioctl` | `fd, comando, argumento`. Consulta/configura o framebuffer ou consulta os eixos do touchscreen. |
| 88 | `reboot` | `magic1, magic2, comando, argumento`. Reinicia normalmente, pede recovery ou desliga. |
| 162 | `nanosleep` | `&timespec, restante`. Pausa por 50 ms em etapas da inicialização ou por 5 s no loop de espera; não pede o tempo restante. |
| 192 | `mmap2` | `endereço sugerido, bytes, proteção, flags, fd, offset em unidades de 4096 bytes`. Mapeia o framebuffer com endereço escolhido pelo kernel, `PROT_READ \| PROT_WRITE` (`1 \| 2`), `MAP_SHARED` (`1`) e offset zero. |

Sem libc, a syscall retorna o erro bruto (`-errno`), sem preencher `errno` para o programa.

## Framebuffer: endereços virtuais e ioctls

O driver do kernel expõe `/dev/fb0`. Depois do `mmap2`, o `/init` escreve pixels na região mapeada. O controlador de display lê esse buffer para enviar a imagem ao painel.

| Código ioctl | Significado | Argumento |
|---|---|---|
| `0x4600` | `FBIOGET_VSCREENINFO`: lê resolução visível/virtual, offsets, bits por pixel e posições dos canais de cor. | Ponteiro para `fb_var_screeninfo` |
| `0x4601` | `FBIOPUT_VSCREENINFO`: solicita um modo ou offset de exibição. | Ponteiro para `fb_var_screeninfo` |
| `0x4602` | `FBIOGET_FSCREENINFO`: lê informações como `smem_len` (bytes disponíveis) e `line_length` (stride). | Ponteiro para `fb_fix_screeninfo` da ABI ARM32 |
| `0x4606` | `FBIOPAN_DISPLAY`: solicita a exibição a partir do offset indicado no framebuffer virtual. | Ponteiro para `fb_var_screeninfo` |
| `0x4611` | `FBIOBLANK`: controla o estado do display. | Inteiro `4` para powerdown, `0` para unblank |

O init mapeia antes de configurar o modo e fazer powerdown/unblank. Para 32 bits por pixel, com `xoffset = 0` como exige a UI, o pixel `(x, y)` começa em `base + (yoffset + y) * stride + x * 4`. Os offsets de canal em `fb_var_screeninfo` são **bits dentro do pixel**; não são endereços. No A01, `stride = 2944` (`0xB80`): a tela tem 720 pixels de largura, mas cada linha ocupa 736 posições de 4 bytes contando o padding. Com duas telas de 1520 linhas, `yoffset` pode selecionar a primeira (`0`) ou a segunda (`1520`).

**O bug que deixou a tela preta:** `mmap2` chegou a retornar, por exemplo, `0xF1FC8000`. Ele é um endereço virtual válido de 32 bits, embora um `long` ARM32 com esse padrão de bits pareça negativo. Só os retornos `-4095` a `-1` são erros de syscall: na representação sem sinal, `0xFFFFF001` a `0xFFFFFFFF`. Por isso o código compara o retorno como `unsigned long`. Esse endereço virtual pode mudar entre boots e não é um endereço físico do painel.

## Touch: códigos de eventos e nós de dispositivo

`/dev/input/eventX` é um nó de dispositivo de caractere. No TWRP e no boot de diagnóstico deste aparelho, o touchscreen FocalTech `fts_ts` apareceu como `event2`. O init procura pelas capacidades em vez de fixar esse índice. O ramdisk inclui `/dev/fb0` (**major 29, minor 0**) e nós evdev de reserva (**major 13, minor `64 + índice`**). Esses pares identificam drivers/dispositivos; não são endereços de memória.

`EVIOCGABS(axis) = 0x80184540 + axis` equivale a `_IOR('E', 0x40 + axis, struct input_absinfo)`: direção de leitura para o userspace (`0x80000000`), tamanho de 24 bytes (`0x00180000`), tipo `'E'` (`0x4500`) e número da operação (`0x40 + axis`). Ele informa o intervalo usado para converter coordenadas do driver em pixels.

| Código | Uso |
|---|---|
| `EV_ABS = 3` | Evento de eixo absoluto. |
| `ABS_MT_SLOT = 0x2F` | Seleciona o slot multitouch; a UI acompanha o slot 0. |
| `ABS_MT_POSITION_X = 0x35`, `ABS_MT_POSITION_Y = 0x36` | Coordenadas brutas do contato. |
| `ABS_MT_TRACKING_ID = 0x39` | ID não negativo inicia um contato; `-1` indica soltura. |
| `EV_SYN = 0`, `SYN_REPORT = 0` | Fecha um quadro de eventos; a UI avalia o toque nessa fronteira. |
| `EV_SYN = 0`, `SYN_DROPPED = 3` | Indica perda de eventos; o código cancela o gesto em andamento. |

Na ABI usada, cada evento ocupa 16 bytes: dois campos de tempo de 32 bits, tipo e código de 16 bits cada e valor de 32 bits. Na inicialização, o `/init` também pode escrever `-1` no atributo `loading` do firmware externo FocalTech para sinalizar falha desse carregamento. Isso permite ao driver seguir para seu fallback interno; não é um comando de gravação de partição.

## Reinício: números mágicos e comandos

`reboot` exige `magic1 = 0xFEE1DEAD` e aceita `magic2 = 672274793` (`0x28121969`). São valores de validação da ABI, não endereços.

| Botão | Comando | Quarto argumento |
|---|---|---|
| Reboot | `LINUX_REBOOT_CMD_RESTART = 0x01234567` | Nulo; boot normal carrega a Hello UI enquanto estiver instalada em `boot`. |
| Power Off | `LINUX_REBOOT_CMD_POWER_OFF = 0x4321FEDC` | Nulo. |
| Reboot TWRP | `LINUX_REBOOT_CMD_RESTART2 = 0xA1B2C3D4` | Ponteiro para a string `"recovery"`; o init não escreve na partição `misc`. A seleção efetiva depende do kernel e do bootloader. |

## Endereços do cabeçalho de boot

Os valores em [`build/build_boot.sh`](build/build_boot.sh) reproduzem o layout do `boot.img` stock. São campos de endereço que o empacotador calcula a partir da base `0x80000000`; são diferentes do endereço virtual retornado ao `/init`.

| Campo | Offset | Endereço no cabeçalho |
|---|---:|---:|
| Kernel Samsung | `0x00008000` | `0x80008000` |
| Ramdisk do `/init` | `0x02000000` | `0x82000000` |
| Tags de boot (campo legado) | `0x01E00000` | `0x81E00000` |
| DTB (descrição do hardware) | `0x01F00000` | `0x81F00000` |
| Segundo estágio | `0x00000000` no script | Seção ausente; o desempacotador reporta endereço `0x00000000`. |

O cabeçalho é **v2** e usa páginas de **2048 bytes** para alinhamento no arquivo. Esse alinhamento é independente das unidades de offset de `mmap2`. O `0x78B0000` em `earlycon=msm_hsl_uart,0x78B0000` é o endereço de registradores da UART de console precoce, herdado da linha de comando stock.

Para conferir os valores no código do kernel, as referências são a tabela de syscalls ARM, `include/uapi/linux/{fb,input,reboot}.h` e os cabeçalhos UAPI de `mman` e `fcntl`.
