# Haiku no HP ProBook x360 435 G7

Projeto independente para o [HP 18Z98LA brasileiro](https://www.hp.com/br-pt/shop/probook-x360-435-g7-18z98la.html). Gera duas imagens USB x86_64 a partir da [versão oficial do Haiku](https://www.haiku-os.org/get-haiku/), com um painel nativo em C++. A variante experimental acrescenta um driver HID sobre I²C, um teclado virtual PT-BR, o Firefox nativo e uma sonda PCI de vídeo.

**Versão 0.30.0 experimental.** No ProBook, a versão 0.28.0 confirmou rolagem com dois dedos, toque na tela e Wi-Fi. A 0.30.0 preserva os [ajustes da 0.29.0](docs/hardware.md#ajustes-da-versão-0290), corrige a interpretação de toques no ELAN e distingue o modo de energia solicitado das medições de consumo. As versões 0.29 e 0.30 ainda precisam de validação física. O microfone, o Bluetooth e a estabilidade em vídeos longos continuam pendentes. Mantenha o Linux e o backup até cumprir as [etapas para migrar para o SSD](docs/validacao.md#quando-migrar-para-o-ssd).

O Firefox do laboratório ganhou um [caminho opcional para compartilhar superfícies Vulkan](docs/graficos.md#superfícies-no-decodificador-do-firefox-em-0300). A rota adaptativa continua padrão. Na [medição no Linux](docs/validacao.md#resultados-de-0300), ela exigiu menos CPU. A composição de páginas no Haiku ainda usa o libxul original.

## Abrir programas pelo teclado

Na imagem experimental, pressione **Windows + Espaço** ou **Alt + Espaço**, digite o nome do programa e pressione Enter. O lançador é o [QuickLaunch](https://codeberg.org/humdinger/quicklaunch), do HaikuPorts. O atalho é criado no início da sessão pelo [probook-sessao](native/Sessao.cpp) e pode ser alterado nas preferências **Shortcuts**. **Windows + M** abre o menu da Deskbar (o ícone da pena).

## Navegação na imagem experimental

Na imagem experimental, abra **Firefox** no menu de aplicativos. A extensão [Leitura ProBook](docs/leitura.md) apresenta o HTML de páginas comuns com um tema escolhido pelo conteúdo. Use **Abrir original** para interagir com o site completo. O seletor na barra de leitura troca o tema sem baixar o documento de novo. Clique em **Salvar tema** para usar a escolha nas próximas visitas ou **Sempre original aqui** para abrir o site completo por padrão. Em textos com pelo menos três subtítulos de segundo nível, use **Seções** para ir direto ao trecho desejado. O Firefox conserva a frequência de animação padrão.

O driver experimental consulta a [capacidade de vídeo](docs/graficos.md#capacidade-de-vídeo), verifica no Haiku os [firmwares SDMA e VCN](docs/graficos.md#firmwares-da-renoir) e prepara no kernel uma cópia de teste seguida de uma atualização de duas regiões. A automação também testa [dois quadros Full HD](docs/graficos.md#dois-quadros-full-hd) sob demanda, sem reservar essa memória durante a navegação. Na compilação, um [teste de DMA](docs/graficos.md#dma-no-qemu) verifica a tabela de páginas e duas cópias de pixels com o dispositivo PCI virtual EDU. Na beta 6, a aceleração da Radeon e a decodificação por hardware continuam pendentes. A imagem básica conserva o WebPositive e os drivers de vídeo oficiais.

## Laboratório Radeon

Uma [terceira imagem isolada](docs/graficos.md#laboratório-radeon) usa o Haiku hrev60317 e um porte experimental de AMDGPU. A compilação padrão continua na beta 6. O laboratório testa cópias Full HD e inclui o RADV recompilado para [Vulkan Video](docs/graficos.md#vulkan-video-na-versão-0180). O [apresentador independente](video/README.md#superfícies-do-ffmpeg) usa as bibliotecas privadas do Firefox para compor H.264, HEVC e VP9 diretamente na imagem de apresentação. A janela de uma página do navegador ainda segue outro caminho.

O [Firefox do laboratório](docs/graficos.md#vp9-e-memória-compartilhada-na-versão-0200) encaminha esses formatos ao FFmpeg privado. Em Linux, o Firefox 162 na Radeon Navi 48 exportou vídeo Full HD para o compositor via DMA-BUF sem a cópia intermediária. Essa rota depende do suporte gráfico do Gecko em Linux. No Haiku, a entrega de vídeo à página ainda passa pela memória do navegador. A VM do Haiku verifica o caminho por CPU. **A Renoir do ProBook segue sem confirmação física.** Esta imagem não é indicada para instalação no SSD.

## Primeiro teste

No Linux do notebook, salve o inventário com `bash tools/inventory.sh > ~/probook-linux.txt` antes de reiniciar. Depois use o [comparador de relatórios](docs/validacao.md#comparação-com-o-linux).

O inventário com entradas `I2C`, `HID` e `HDA` continua válido na versão 0.30.0. Veja os [identificadores coletados](docs/hardware.md#identificadores-do-equipamento-testado-no-linux).

Se já tem as imagens em `out/media/`, comece por **probook.img**. Use *Try Haiku*, abra **ProBook** e salve o relatório. Leia o [roteiro de teste e instalação](docs/validacao.md) antes de alterar qualquer partição.

| Arquivo em `out/media/` | Conteúdo |
| --- | --- |
| `probook.img` | Haiku oficial com o pacote `probook_tools`. Mantém os drivers de fábrica do Haiku. |
| `probook-i2c.img` | Inclui `probook_i2c` para os dispositivos ELAN observados no ProBook e `probook_teclado`. Acrescenta Firefox, a extensão de leitura, as bibliotecas do navegador e a sonda de vídeo. |
| `*.hpkg` | Pacotes nativos compilados para a base indicada em `release.json`. |
| `SHA256SUMS` | Somas das duas imagens modificadas e dos cinco pacotes locais. |

![Painel ProBook no Haiku em QEMU. A resolução e o estado do brilho são da máquina virtual.](docs/painel.png)

A partir da versão 0.6.0, **Reiniciar teste** guarda a rodada anterior na memória do painel. Basta salvar um relatório no final da sessão. O [roteiro de validação](docs/validacao.md#validação-da-versão-0120) separa os testes automáticos dos que dependem do equipamento físico. **Gravar e ouvir (4 s)** reproduz a captura sem criar arquivo. O botão **Testar saída** toca dois tons e **Testar microfone (4 s)** mede a entrada padrão sem salvar áudio.

O painel oferece nove alvos de toque, ajuste de brilho quando o driver expõe essa função e o comando `probook-report`. O relatório local filtra IDs e caminhos de dispositivos. Não envia dados. Há também inventários para [Windows](tools/inventory.ps1) e [Linux](tools/inventory.sh).

## Digitação no modo tablet

Na imagem experimental, abra **Teclado** no menu de aplicativos ou em `/boot/system/apps/Teclado`. Toque no campo de texto desejado. O teclado flutua sobre as janelas e mantém o foco no aplicativo. **Shift** vale para a próxima tecla, **Mover** alterna entre as bordas superior e inferior e **Fechar** oculta o teclado. Os acentos e o ç têm teclas próprias.

![Teclado virtual PT-BR executado no Haiku](docs/teclado.png)

O teclado é um pacote separado. Para usá-lo no Haiku instalado sem o driver experimental, coloque apenas `probook_teclado-*.hpkg` em `/boot/system/packages/` e reinicie. Use a versão x86_64 correspondente à base testada. O complemento roda no servidor de entrada do Haiku. Ele recebe cliques e toques reconhecidos pelo sistema. Não ativa o sensor de rotação nem desliga o teclado físico ao dobrar a tela.

## Gerar as imagens no Linux

Use Python 3.11 ou superior, Git e curl. Para montar e verificar as imagens, use G++ com C++17, QEMU x86_64 com ALSA e o dispositivo PCI EDU, OVMF, mtools, dosfstools e FFmpeg com libvpx, libx264 e libaom. Reserve cerca de 10 GB livres e 3 GB de RAM para compilar ou 6 GB para as duas VMs de teste, além da memória do host. O caminho testado usa KVM. Em Debian ou Ubuntu, os pacotes são `python3 git curl g++ qemu-system-x86 qemu-system-gui ovmf mtools dosfstools ffmpeg`.

```bash
git clone https://github.com/wkoch/HaikuOS.git
cd HaikuOS
python3 -m unittest discover -s tests -v
python3 tools/probook.py images
python3 tools/probook.py verify
```

A compilação usa GCC e os cabeçalhos da própria mídia oficial em uma VM descartável, sem rede e com discos virtuais. O host baixa a ISO, o código e os pacotes de [browser.json](browser.json) antes do boot. Ao preparar o kit, baixa também os dois firmwares e a licença da AMD, com SHA-256 fixado em [check_firmware.py](tools/check_firmware.py). Esses arquivos entram somente no pacote de vídeo da imagem experimental. O programa confere o SHA-256 da ISO, extrai o código do driver pelo commit fixado e aplica os patches em uma cópia privada. O resultado usa o kernel oficial. Não recompila todo o sistema nem grava dispositivos físicos.

O comando `verify` confere o manifesto e as somas, inicializa cada imagem por USB e NVMe emulados e compara a unidade de boot reportada pelo Haiku com a esperada. Também executa `probook-report`, valida os pacotes e testa digitação ABNT2 nas duas variantes e o teclado virtual na experimental. Na variante USB experimental, testa ainda a entrada HDA silenciosa, a saída de áudio e o histórico do painel a cada reinício do teste. Na variante NVMe experimental, injeta um tom sintético e verifica a frequência após a captura e a reprodução. Verifica a leitura automática, a abertura do original e a preferência salva após reiniciar o Firefox. Também testa WebAssembly, Canvas, WebGL, vídeo VP8 e [H.264, VP9 e AV1 em 1080p60](docs/graficos.md#reprodução-em-1080p) no Firefox em uma página local. Os relatórios de QEMU ficam em `out/checks/`. A verificação usa discos temporários e não instala o sistema.

Para repetir os testes do Firefox em uma única VM, use `python3 tools/probook.py verify-browser`. O comando usa a imagem experimental por NVMe emulado e grava em `out/browser-checks/`, preservando os relatórios da verificação completa. Para conferir um fluxo VP9 contínuo de 60 segundos, execute `PROBOOK_MINUTE_VP9=1 python3 tools/probook.py verify-browser`. A automação suspende a captura de tela por 25 segundos no teste curto e 80 segundos no longo para reduzir a interferência na reprodução.

O cache fica em `~/.cache/haiku-probook/`. Ao recompilar, a mídia anterior é movida para `out/previous-*/media/`. Cada conjunto ocupa cerca de 2,8 GB. Remova os antigos quando não precisar deles. O kit e os logs de teste em `out/` são regenerados. Se necessário, indique o firmware com `OVMF_CODE=/caminho/OVMF_CODE_4M.fd`. A automação usa os menus em inglês e o teclado padrão da imagem. Se o boot demorar, aumente `BOOT_WAIT` em segundos. Consulte `out/build.log` ou `out/timeout.ppm` em caso de erro. A emulação sem KVM pode exigir ajustes.

## Atualizar o projeto

A [rotina do GitHub Actions](.github/workflows/haiku.yml) testa as ferramentas e reaplica os patches a cada push. Às segundas-feiras e na execução manual também procura uma base nova e atualizações no HaikuPorts e mostra o diff no resumo da execução. Quando detecta uma mudança, compila a nova base e executa os quatro testes de boot. Para repetir mesmo sem mudança, abra [Actions → Haiku x86_64](https://github.com/wkoch/HaikuOS/actions/workflows/haiku.yml), escolha **Run workflow** e marque a opção de compilar e inicializar as imagens. Após o sucesso, o artefato `probook-x86_64` guarda por sete dias os pacotes HPKG, as somas e o manifesto. As imagens completas ficam fora do GitHub. O fluxo não altera a branch principal nem instala nada no notebook.

```bash
python3 tools/probook.py check
python3 tools/probook.py update
python3 tools/browser.py update
git diff -- release.json browser.json
python3 tools/probook.py images
python3 tools/probook.py verify
```

- `check` retorna 0 para a versão atual, 2 quando há atualização e 1 em caso de erro. A detecção usa o arquivo x86_64 anunciado pelo Haiku, evitando branches de pré-lançamento.
- `update` compara a soma publicada da ISO e a revisão do ramo da versão. Só grava o novo manifesto se os patches aplicarem. Revise a origem, a soma e o diff. Em caso de conflito, adapte ou retire o patch e teste de novo.
- `iso` baixa e verifica só a mídia oficial. `prepare` gera só o kit em `out/kit`. Com o ambiente de desenvolvimento correspondente no Haiku, execute `bash build.sh` dentro do kit ou acrescente `--i2c` para compilar também o driver.
- Teste a nova mídia antes de versionar `release.json` e `browser.json`. Guarde uma cópia da mídia anterior. Mantenha o sistema instalado pelo atualizador do Haiku e confira os pacotes locais a cada troca de versão. Uma revisão nova do ramo só atualiza as fontes extraídas. O sistema da imagem segue a ISO publicada.

## Base e limites

O [manifesto](release.json) fixa o ramo, o commit do [espelho de código do Haiku](https://github.com/haiku/haiku) e o SHA-256 da ISO oficial. No primeiro teste, a ISO R1/beta6 era hrev59866+79. Os arquivos do driver e de configuração extraídos da revisão posterior do ramo eram iguais aos da revisão da ISO. As imagens locais têm somas próprias e não são distribuições oficiais.

Consulte a [matriz de hardware](docs/hardware.md) e o [roteiro de validação](docs/validacao.md). O código fica separado do projeto Haiku. A [política de contribuições do Haiku](https://github.com/haiku/haiku/blob/r1beta6/AGENTS.md) não aceita material produzido com assistência de IA. Não envie estes patches ao projeto original.

Os fontes de terceiros preservam as licenças dos respectivos autores. A compilação inclui o aviso e os créditos do Haiku no pacote do driver.
