# Mongodroid

Sistema Linux experimental para aparelhos móveis, com um `/init` próprio.
O [Galaxy A01 SM-A015M](devices/samsung/sm-a015m/README.md) é o primeiro
perfil de referência. O build usa o kernel e o DTB stock desse aparelho.

[Compilar o sistema](docs/build.md) · [Empacotar apps](docs/apps.md) ·
[Preparar outro aparelho](docs/porting.md)

## Início rápido: da ROM ao KGSL Circle

### 1. Prepare o Windows e a ROM

- Use Ubuntu **x86-64** (nativo ou no WSL) para o build. Para gravar pelo Odin, tenha Odin e os drivers USB Samsung no Windows.
- Clone o repositório em um caminho sem espaços e reserve vários gigabytes livres para extrair a ROM. Os caminhos abaixo são exemplos; ajuste-os ao seu computador.
- Use um **Galaxy A01 SM-A015M** com o firmware de referência **`A015MUBS5CWI3`**. Para gravar uma imagem customizada, o bootloader já precisa estar desbloqueado. Faça backup dos dados antes de gravar.
- Extraia o ZIP da ROM, se houver, e guarde `AP_A015MUBS5CWI3_*.tar.md5` e `BL_A015MUBS5CWI3_*.tar.md5` numa pasta fora do repositório, por exemplo `C:\A01\stock`.

No Ubuntu, instale as dependências antes de rodar o build:

```bash
sudo apt update
sudo apt install build-essential git curl python3 lz4 e2fsprogs file util-linux ca-certificates
```

### 2. Compile e valide

No PowerShell:

```powershell
Set-Location C:\A01\mongodroid
.\make.ps1 build -RomDir "C:\A01\stock"
.\make.ps1 test
```

Você também pode rodar só `.\make.ps1`: se faltarem os insumos da ROM, abre uma janela para selecionar **AP e BL juntos**. Para apenas baixar as dependências e extrair os insumos em `local/`, use `.\make.ps1 setup -RomDir "C:\A01\stock"`.

No Ubuntu/WSL, a sequência equivalente é:

```bash
cd /mnt/c/A01/mongodroid
make build ROM_DIR=/mnt/c/A01/stock
make test
```

Com `local/` pronto, `make build` ou `.\make.ps1 build` recompila, valida
e atualiza os TARs Odin. Se o cache estiver incompleto ou inválido, repita
o comando com a pasta da ROM.

### 3. Grave no Odin

Depois de `BUILD OK`, confira os arquivos em `artifacts/`:

| Arquivo | Uso |
|---|---|
| `Mongodroid_SM-A015M_A015MUBS5CWI3_AP.tar` | Gravar o boot do Mongodroid no campo **AP** |
| `stock-boot-restore.tar` | Restaurar o boot original pelo mesmo campo **AP**, se necessário |
| `mongodroid-a01.img` | Imagem bruta gerada pelo build |

1. Desligue o A01 e entre no **Download Mode**. Com o telefone desligado, mantenha **Volume +** e **Volume −** pressionados ao conectar o cabo USB ao PC. Na tela de confirmação, siga a opção indicada para continuar no Download Mode.
2. Abra o Odin e confirme que o aparelho foi reconhecido em **ID:COM**.
3. Em **AP**, selecione apenas `artifacts\Mongodroid_SM-A015M_A015MUBS5CWI3_AP.tar`. Deixe **BL**, **CP** e **CSC** vazios e mantenha **Re-Partition** e **Auto Reboot** desmarcados.
4. Clique em **Start** e aguarde o resultado sem desconectar o cabo. Se aparecer **PASS**, reinicie o aparelho manualmente e confira se o Mongodroid inicia. Se o Odin rejeitar a gravação, anote o erro antes de tentar novamente.

`make test` verifica o conteúdo da imagem no computador; o primeiro boot é a confirmação no aparelho. O TAR de restauração repõe a partição de boot, não substitui um backup completo.

### 4. Confira a GPU no aparelho

Abra **KGSL Circle** na tela inicial. O resultado esperado é um anel ciano
com a mensagem `KGSL GPU DRAW OK`. Para verificar o resultado pela serial
ou usar TWRP em vez de Odin, veja o [guia GPU/KGSL](docs/gpu-kgsl.md#instalação-e-teste-no-aparelho).

### 5. Limpe ou recomece do zero

| PowerShell | WSL | O que apaga |
|---|---|---|
| `.\make.ps1 clean` | `make clean` | `artifacts/`, `logs/`, pacotes gerados e binários nativos de Doom e KGSL Circle |
| `.\make.ps1 clean-setup` | `make clean-setup` | Tudo acima e `local/`, incluindo dependências baixadas, insumos extraídos e relatórios de coleta |

Para repetir do zero, rode `.\make.ps1 clean-setup` e depois `.\make.ps1` para selecionar a ROM novamente, ou repita o comando com `-RomDir`. Se quiser conservar o TAR de restauração ou algum log, copie-o para fora dessas pastas antes da limpeza.
Os dois alvos preservam `work/` e os AP/BL guardados fora do repositório.

### Para que serve `local/`?

O setup cria `local/` automaticamente para guardar os **insumos reutilizados pelos builds**:

| Pasta | Conteúdo |
|---|---|
| `local/tools/` | Toolchain ARM e dependências, como musl, QuickJS e as ferramentas de extração |
| `local/samsung/sm-a015m/` | Boot original, kernel, DTB, `vendor.img` e firmwares Wi-Fi e GPU extraídos da ROM |
| `local/probes/` | Relatórios de coleta, se você rodar a ferramenta de diagnóstico |

`local/` é ignorada pelo Git. Os arquivos originais `AP` e `BL` ficam fora dela; a imagem e os TARs para o Odin saem em `artifacts/`. `clean` mantém `local/`; `clean-setup` a apaga. Se ela estiver vazia, `.\make.ps1` pede a ROM e prepara os insumos novamente.

| Pasta | Conteúdo |
|---|---|
| `src/init.c` | Ponto de entrada do `/init` |
| `src/system/` e `src/graphics/` | Serviços do sistema, framebuffer e imagens |
| `src/runtime/` e `src/ui/` | Runtime dos apps, módulos nativos e interface JavaScript |
| `src/network/`, `src/storage/` e `src/usb/` | Wi-Fi, HTTP, arquivos, serial e modo pendrive |
| `build/` | Compilação, empacotamento e validação |
| `apps/` | Código e manifesto de cada app |
| `devices/` | Perfis e insumos exigidos por aparelho |
| `tools/` | Coleta de informações do aparelho |
| `local/` | Firmware e dependências locais, ignorados pelo Git |
| `artifacts/` | Imagem e TARs finais; pacotes em `apps/` e intermediários em `work/` |
| `logs/` | Logs de boot e relatórios de diagnóstico |
| `reference/` | Código gráfico do TWRP usado para consulta |

## Interface e fonte

A interface usa a resolução nativa de 720 × 1520 do A01, com uma grade de
ícones em três colunas, teclado compartilhado compacto e barras de sistema.
A fonte Ubuntu Mono é rasterizada com antialiasing em células de 12 × 24 pixels;
o Terminal conserva a mesma largura fixa para alinhamento das colunas. O atlas
inclui ASCII e Latin-1; caracteres fora desse intervalo aparecem como `?`.
A fonte é disponibilizada sob a Ubuntu Font Licence 1.0; a licença está em
`src/graphics/Ubuntu-font-LICENSE.txt` e em `/etc/Ubuntu-font-LICENSE.txt` no aparelho.

Para capturar a tela pela serial, veja `build/SCREEN-CAPTURE.md`.

## Compilar e verificar

Para testar a GPU no aparelho após gravar o boot, abra **KGSL Circle** e
confira o [guia de validação KGSL](docs/gpu-kgsl.md#instalação-e-teste-no-aparelho).

O build com Wi-Fi inclui o módulo e a calibração de `WIFI_VENDOR_IMAGE` e os
arquivos `wcnss.*` de `WIFI_FIRMWARE_DIR`. Veja a
[receita do A01](devices/samsung/sm-a015m/README.md). Na tela **ABOUT**,
`WLAN0 UP` indica que o driver subiu; ainda
não significa que o aparelho se associou a uma rede ou recebeu IP.

### Progresso do Wi-Fi

- O Mongodroid já inicializa `wlan0` e lista redes pelo menu **WIFI**.
- No TWRP, o `wpa_supplicant` 2.11 ARM32 com musl/WEXT foi testado em WPA2-PSK
  (`wpa_state=COMPLETED`). O BusyBox `udhcpc` obteve um lease e o hook
  `src/network/dhcp.sh` configurou o IPv4, a rota padrão e o DNS.
- A imagem inclui `/bin/wpa_supplicant`, `/bin/wpa_cli`, `/bin/busybox`,
  `/wifi/connect` e `/wifi/dhcp.sh`. O comando `/wifi/connect` recebe o caminho
  de um arquivo de configuração WPA fornecido em tempo de execução e espera a
  autenticação antes de iniciar o DHCP. Nenhuma credencial está embutida.
- No menu **WIFI**, selecione uma rede para abrir o teclado WPA2. **CHANGE KEYS**
  alterna maiúsculas, minúsculas e símbolos básicos. **CONNECT** inicia WPA2 e
  DHCP em segundo plano e exibe o IPv4 quando disponível. A senha é usada em
  RAM e o arquivo temporário é removido após a tentativa. O fluxo completo
  pela UI ainda precisa de validação no aparelho.

- **WIFI** mostra o estado da interface e destaca a rede associada. **DETAILS**
  consulta o estado WPA e mostra IPv4, gateway, DNS, MAC, BSSID, sinal e frequência
  quando o driver fornece esses dados. **DISCONNECT** pausa a associação e
  encerra o DHCP; **FORGET** também remove o perfil salvo. **WIFI ON OFF**
  baixa ou sobe `wlan0`; não corta fisicamente a alimentação do chip.

As preferências de brilho e tempo de bloqueio e o último perfil WPA2 que
obteve IP ficam no diretório `/cache/mongodroid` (visto pelo TWRP). O Mongodroid
tenta reconectar a esse perfil ao iniciar. O perfil contém a chave
WPA2 derivada, que ainda dá acesso à rede; o diretório é privado do root.
Gravar outra imagem em `boot` preserva os arquivos; limpar `/cache` apaga-os.

### App HTTP

**Notes** e **Mini Postman** são apps `.hlapp`. O Mini Postman usa a API
assíncrona `fetch` do Mongodroid, disponível também para outros apps:

```js
import { fetch } from "hello:http";

async function loadPage() {
  const response = await fetch("https://example.com");
  if (!response.ok) throw new Error(`HTTP ${response.status}`);
  return response.text();
}
```

Para usar `import`, coloque `"type": "module"` no `manifest.json` do app.
O ponto de entrada pode exportar `onTouch(phase, x, y)` para receber eventos.
Pacotes sem `type` continuam sendo carregados como scripts, com `fetch`
e `Headers` disponíveis globalmente.

`fetch` aceita URLs HTTP/HTTPS e as opções `method`, `headers`, `body` (texto)
e `redirect`. A resposta oferece `status`, `ok`, `url`, `headers`, `text()`,
`json()` e `arrayBuffer()`. Respostas HTTP 4xx/5xx são retornadas normalmente;
falhas de conexão rejeitam a promessa. Há limite de 1 MiB por resposta e 15 s
por requisição. A API não implementa streaming ou cancelamento de navegador.
O build verifica o SHA‑256 do curl estático ARMv7 e inclui um bundle de CAs
(`CURL_CA_BUNDLE_FILE` permite substituí-lo).

### Transferência de arquivos USB

O MTP foi removido. O Mongodroid agora exporta um **volume FAT16 de 16 MiB**
chamado `HELLO` como se fosse um pendrive: o Windows mostra uma unidade com
letra no Explorador de Arquivos. O volume é um arquivo em
`/mongodroid-cache/mongodroid/storage.img` (`/cache/mongodroid/storage.img` no
TWRP) e só uma das partes pode usá-lo por vez.

O controle fica em **Settings → File transfer** (o semáforo na barra superior
mostra `PC` em verde quando o PC tem o volume e `USB` em cinza quando ele está
com o aparelho). Também há comandos na serial:

- `storage` mostra o estado, se o volume está montado no aparelho e o último
  código de falha;
- `storage-on` cria (na primeira vez) e apresenta o volume ao PC;
- `storage-off` devolve o volume ao aparelho e monta em `/mnt/usb`.

Enquanto o modo pendrive está ligado, o app **Files** bloqueia o volume
`USB DRIVE` para evitar corrupção: termine as cópias, ejete `HELLO` no
Explorador e desligue o modo antes de abrir os arquivos no aparelho.
O volume aparece em **Files** como a pasta `USB DRIVE` na raiz,
com o mesmo visualizador de imagens do `/home`. Limpar o cache pelo TWRP
apaga o volume junto com o `/home`.

Para passar um arquivo entre `/home` e `USB DRIVE`, selecione o arquivo,
toque em **COPY** ou **MOVE**, abra a pasta de destino e toque em **PASTE**.
O destino não é sobrescrito se já tiver um arquivo com o mesmo nome.

### Armazenamento grande (`/data`) e Alpine

A partição antiga do Android (`userdata`, f2fs, 24 GiB) é montada em `/data`
na inicialização. O `/home` fica em `/data/mongodroid/home`, com a cópia em
`/mongodroid-cache/mongodroid/home` como reserva. O Windows não lê f2fs: use o
`USB DRIVE` para trocar arquivos com o PC.

O Alpine ARMv7 vive em `/data/mongodroid/alpine` e é mantido pelo `apk`:

```
exec busybox chroot /data/mongodroid/alpine /bin/sh
```

Para o `apk` funcionar dentro do chroot, `/dev`, `/proc` e `/sys` precisam
ser montados com `mount -o bind`. Um `nmap` foi instalado dessa forma para
validar o processo.

A serial aceita `exec <comando>` e devolve a saída pelo mesmo canal. É um
canal de administração: qualquer pessoa com acesso USB pode executar
comandos como root.

### Terminal

O app **Terminal** abre um shell do Alpine (`/bin/sh -l`) dentro de um PTY,
com `/dev`, `/proc`, `/sys` e `/home` montados no chroot. Ele usa primeiro
`/data/mongodroid/alpine`; se essa árvore não existir, também reconhece a
instalação legada em `/data/hello/alpine`, sem mover os dados. `KEYS` abre o
teclado; `TAB`, `CTRL-C`, `ESC`, `UP` e `DN` ficam na barra. O shell roda como
root e não há limite de comandos.

O terminal anuncia `TERM=xterm-256color` e implementa cores ANSI/256, estilos,
movimento do cursor, limpeza de tela e tela alternativa, além de até 500 linhas
de histórico. É uma implementação compacta de VT/xterm, não um emulador completo;
alguns programas interativos podem exigir recursos ainda não suportados.

A interface serial continua disponível durante a troca. Com o modo desligado,
o computador pode mostrar um leitor removível sem mídia.


Ao iniciar o Mongodroid, o kernel expõe uma porta serial USB CDC ACM. No
Windows, procure **USB Serial Device (COMx)** no Gerenciador de Dispositivos.
Com o Mongodroid aberto (fora do TWRP), teste pelo PowerShell:

```powershell
[System.IO.Ports.SerialPort]::GetPortNames()
$port = [System.IO.Ports.SerialPort]::new('COM3', 115200)
$port.NewLine = "`n"
$port.ReadTimeout = 2000
$port.DtrEnable = $true
$port.Open()
try {
    $port.WriteLine('ping')
    $port.ReadLine()   # PONG
    $port.WriteLine('status')
    $port.ReadLine()   # OK mongodroid wifi=... connection=... storage=...
} finally {
    $port.Dispose()
}
```

Troque `COM3` pela porta detectada. O protocolo recebe uma linha por comando,
terminada em LF ou CRLF. `status` retorna os estados internos de Wi-Fi e
conexão e indica se o armazenamento de preferências está disponível.

#### Componentes da interface

As telas do sistema são árvores de componentes em JavaScript puro. `Container`
é a raiz que renderiza a árvore no framebuffer. Uma função pode receber
propriedades e filhos para compor um novo componente:

```js
function ActionCard({ title, children }) {
  return Card({ width: 320, height: 120, padding: 12 }, [
    Column({ gap: 8 }, [Text(title), ...children]),
  ]);
}

Container({ backgroundColor: 0xf4f4f0 }, [ActionCard({
  title: "FILE TRANSFER",
  children: [Button("EXPORT", { height: 48, onPress: toggleTransfer })],
})]);
```

Os primitivos são `Text`, `Button`, `Input` e `Select`. `Input` exibe o valor
e o cursor; a tela fornece o valor e trata o teclado. `Select` exibe as opções
lado a lado, recebe o `value` selecionado e chama `onChange` ao tocar.
`Row`, `Column` e `Card` organizam e agrupam filhos. As medidas são em pixels,
relativas ao pai. Um tamanho omitido ocupa o espaço restante.
Em `Row` ou `Column`, use `flex: 1` para dividir o espaço disponível entre
filhos, ou pesos como `flex: 2` para dar mais espaço a um deles. Um tamanho
explícito serve de base antes da divisão. `alignItems: "center"` ou `"end"`
alinha no eixo transversal; `alignSelf` altera o alinhamento de um filho.
Use `margin` para o espaço por fora, `padding` para o espaço por dentro e
`gap` entre os filhos. `margin` e `padding` aceitam um número para todos os
lados ou um objeto como `{ top: 24, horizontal: 16 }`.
Os espaçamentos compartilhados e os ajustes por tela ficam em `src/ui/spacing.js`.
Para testar as cores, edite `src/ui/theme.js`. Por exemplo, adicione
`settings: 0xe6f0ff` dentro de `backgrounds`.
Use `backgroundColor: 0xRRGGBB` nas propriedades de um componente para colorir
só aquele bloco.
O desenho e os toques usam o mesmo layout. Os apps `.hlapp` em modo módulo
podem importar os mesmos componentes de `hello:ui`. `Container` posiciona a
origem do app abaixo da barra superior e termina antes do dock. Para usar
`hit(x, y)`, passe as coordenadas recebidas em `onTouch` sem conversão.
Os pacotes antigos continuam com `rect` e `text`.

### DoomGeneric

No WSL, rode `bash build/build-doom.sh` para compilar a revisão fixada do
DoomGeneric em ARM32. No PowerShell, rode
`.\build\build-app.ps1 -AppPath apps/doom -OutputDir apps` para criar um
`apps/doom.hlapp` com o executável, a interface JavaScript e o IWAD do
DOOM Shareware embutido. Não é necessário copiar um WAD para `/home`.

O app usa `hello:process` para iniciar um auxiliar nativo do próprio pacote.
O JS cuida dos controles e o motor C entrega pixels por uma superfície
compartilhada. O limite do pacote é 32 MiB. O protótipo não tem som.
Em primeiro plano, o Doom recebe atualizações a cada 29 ms; a manutenção
do sistema continua no intervalo de 250 ms. Auxiliares nativos herdam os privilégios
do worker; instale pacotes nativos apenas de fontes confiáveis.

O dock tem **Recentes · Home · Voltar**. Home volta ao launcher e mantém
o app aberto; Recentes permite retomar ou fechar cada janela. Até quatro
apps podem ficar abertos, cada um em um processo Linux com PID próprio,
exibido em Recentes. Só a janela visível recebe toques. Requisições
`fetch()` já iniciadas podem terminar em segundo plano.

Para testar uma alteração nos arquivos de `src/ui/` sem reiniciar, feche o terminal
serial e rode na raiz do repositório:

```powershell
.\build\send-ui.ps1 -Port COM11
```

Em seguida, toque em **ABOUT → RELOAD UI** no A01. O envio prepara a
interface em RAM; o botão aplica a versão nova. Se a inicialização do
script falhar, a interface anterior continua ativa. Ao reiniciar, volta
a interface embutida na imagem. O reload recria o estado da interface
JavaScript, sem reiniciar a conexão Wi-Fi.

Veja [Syscalls, ioctls e endereços](SYSCALLS-E-ENDERECOS.md) para entender a interface entre o `/init`, o kernel Samsung e o bootloader.
### Mini Postman (`.hlapp`)

Após instalar a imagem de boot com suporte ao Mini Postman, rode na raiz do
repositório (use a porta COM exibida pelo Windows):

```powershell
.\build\build-app.ps1 -AppPath .\apps\mini-http -OutputDir .\apps
.\build\install-app.ps1 -Port COM12 -App .\apps\mini-http.hlapp
```

O launcher troca o atalho HTTP pelo **Mini Postman** quando detecta o pacote.
Toque no método para alternar entre GET, POST, PUT, PATCH, DELETE, HEAD e
OPTIONS. Use **EDIT** nas abas **URL**, **HEADERS** (um `Nome: Valor` por linha)
e **BODY** (texto ou JSON). Para enviar JSON, adicione `Content-Type:
application/json` nos headers. **SEND** abre a aba **RESPONSE**, que mostra o
status HTTP, cabeçalhos e uma prévia rolável de até 4 KiB.

O pacote instalado persiste após reiniciar; a requisição editada fica apenas
na sessão em que o app estiver aberto.

As barras superior e inferior pertencem ao sistema. Um `.hlapp` desenha entre
`appTop` (inclusive) e `appHeight` (exclusive), em coordenadas da tela. O app
pode chamar `setBarColor(0x334455)` para pedir uma cor comum às duas barras, ou
`setBarColor(null)` para voltar à cor da Home. O sistema escolhe a cor do texto e
dos ícones e continua tratando os botões Voltar e Home.

### Gallery e visualizador de imagens

Com a imagem de boot atualizada, instale `apps/gallery.hlapp` com
`build/install-app.ps1`. Para refazer o pacote, use `build/build-app.ps1`
com `-AppPath .\apps\gallery -OutputDir .\apps`.

O **Gallery** mostra pastas e miniaturas de PNG/JPEG em `/home`. Abra uma
pasta para ver suas fotos; use **Refresh** após copiar arquivos. A mesma
visualização abre pelo **Open** do Files. As teclas `-`, `FIT` e `+` controlam
o zoom; arraste para explorar a foto ampliada. **Voltar** retorna à lista.
Arquivos acima de 32 MiB ou 24 megapixels não são abertos; a imagem exibida
é reduzida a até 1600 pixels no lado maior.
