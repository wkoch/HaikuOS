# Vídeo e navegação no ProBook 0.20.0

## Firefox no Haiku

A imagem experimental inclui o [Firefox nativo do HaikuPorts](https://github.com/haikuports/haikuports/tree/master/www-client/firefox) 161.0-1 para x86_64 e o [Leitura ProBook](leitura.md). O pacote de leitura mantém a configuração padrão de animações do navegador. **Abrir original** carrega o site com seus próprios recursos.

## Reprodução em 1080p

O [gerador](../tools/video_samples.py) usa o FFmpeg para codificar cinco segundos da mesma cena de teste em H.264, VP9 e AV1. A entrada é 1920 × 1080 a 60 quadros por segundo, com taxa alvo de 8 Mbit/s, sem som. O Firefox recebe o arquivo completo antes da medição e exibe o vídeo em uma janela de até 960 pixels CSS de largura. A [página local](../tools/web.html) confere o fim do vídeo, os 300 quadros informados e uma amostra da imagem. O total de descartes é registrado separadamente. O teste permite descartes e falha se todos os quadros forem descartados.

O Firefox também envia um quadro de vídeo VP8 de 160 × 90 para uma textura WebGL. O teste executa os shaders e compara os 14.400 pixels RGB com o Canvas 2D. O limite da diferença absoluta média é de 4 níveis por canal na escala de 0 a 255. O teste inclui WebAssembly e criação de uma oferta WebRTC local sem câmera nem microfone. Não cobre chamadas entre usuários, transmissões protegidas ou DRM.

A etapa final mede quatro segundos de animação em Canvas e registra os intervalos entre callbacks de `requestAnimationFrame`, inclusive os percentis 95 e 99 e a maior pausa. Uma taxa abaixo de 45 chamadas por segundo interrompe a validação da VM. Esse critério só existe no teste. A frequência de apresentação no painel físico depende também do compositor e do monitor.

O [servidor](../tools/webtest.py) escuta apenas na interface de loopback da VM isolada, com dois processadores virtuais, 4 GiB de RAM e KVM. A medição de CPU usa a diferença do tempo ativo dos dois processadores dividida pelo tempo decorrido e pela quantidade de processadores. Inclui o Haiku e todos os programas da VM. As medições não determinam a temperatura, a autonomia ou a ocupação da Radeon no HP.

### CPU com o artigo parado

A [página de teste](../tools/web.html) apresenta o mesmo artigo em duas situações. Em leitura, o servidor entrega o HTML, espera três segundos e mede a CPU por quatro segundos. O teste interrompe a medição se detectar outro pedido do artigo, do CSS ou do vídeo nesse intervalo. O monitor da VM espera nove segundos depois de reconhecer o botão, troca o tema, restaura a seleção automática e clica em **Abrir original**. A troca deve ocorrer sem novo pedido do artigo.

No original, após as amostras de vídeo, o artigo aparece com nove cartões de carregamento, cada um com duas animações CSS. A medição começa três segundos depois e também dura quatro segundos. O teste confere as 18 animações e registra a diferença de uso de CPU em pontos percentuais. A diferença usa os valores anteriores ao arredondamento. Nenhum limite de CPU decide a aprovação.

O cenário mede o custo de manter uma página animada aberta. A página é sintética e as medições ocorrem em momentos diferentes. Um site estático pode apresentar pouca ou nenhuma diferença. A amostra exclui a maior parte do carregamento e não mede rolagem, temperatura nem consumo elétrico.

### Duas execuções da versão 0.14.0

As três últimas colunas contam os descartes em 300 quadros por vídeo. A coluna Canvas indica chamadas de animação por segundo.

| Execução em QEMU | CPU em leitura | CPU no original com 18 animações | Canvas | H.264 | VP9 | AV1 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Verificação completa | 3,2% | 14,5% | 60,1 | 0 | 1 | 11 |
| Uma VM | 3,1% | 13,4% | 60,2 | 0 | 0 | 1 |

A primeira rodada usou duas VMs em paralelo e capturas periódicas de tela. Na segunda, apenas a VM NVMe experimental estava ativa e o monitor dispensou capturas nos 25 segundos após abrir o original. Duas condições mudaram juntas, então não é possível atribuir uma diferença de desempenho a uma delas. O comando `python3 tools/probook.py verify-browser` repete o segundo cenário em `out/browser-checks/`. A pausa das capturas também passou a valer nas próximas verificações completas. O sistema da VM usou `llvmpipe`.

Os resultados variam com a carga e a CPU do host. São amostras curtas de um sistema virtual. Para comparar execuções, consulte as linhas `video`, `firefox result` e `firefox normal fps` em `out/checks/probook-i2c-nvme.txt`.

### Verificação completa da versão 0.15.0

O Firefox no Haiku virtual usou `llvmpipe`. A CPU da VM marcou 3,4% em leitura e 14,0% no original com 18 animações. O Canvas registrou 60,1 chamadas por segundo. Em 300 quadros por vídeo, o navegador descartou três em VP9 e nenhum em H.264 e AV1. Os ensaios de memória Full HD já haviam terminado quando o Firefox abriu. Esses resultados não medem aceleração na Radeon.

## Capacidade de vídeo

O módulo [probook_gpu](../native/Renoir.cpp) consulta um registro de tamanho se o dispositivo for reconhecido, a memória PCI estiver habilitada e o framebuffer de boot couber na região BAR0. A [seleção de registros](../native/VideoMemory.h) usa páginas fixas mapeadas uma por vez, somente para leitura. O driver libera cada mapeamento assim que termina a consulta. O processo do usuário não escolhe endereço nem tamanho.

- Na Renoir, o deslocamento de 32 bits na BAR5 resulta do [segmento NBIF0 da AMD](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/renoir_ip_offset.h#L991) e do [registro RCC_CONFIG_MEMSIZE](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/asic_reg/nbio/nbio_7_0_offset.h#L4250-L4251). O valor corresponde a MiB e precisa ser verificado no HP.
- Na [VGA do QEMU](https://www.qemu.org/docs/master/specs/standard-vga.html), a BAR2 contém os registros DISPI. A leitura do índice 10 usa unidades de 64 KiB. Os testes usam 16 MiB via USB e 32 MiB via NVMe.
- `gpu_memory` mostra a capacidade informada e o menor valor entre ela e o tamanho da janela PCI. Não mede a ocupação, memória livre ou potência da GPU.

## Caminho até a Radeon

O inventário identifica a AMD Renoir `1002:1636`, subsistema HP `103c:8735`. O HP iniciou em 1920 × 1080 com `/dev/graphics/framebuffer`. A entrada do [radeon_hd](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp#L506-L659) está dentro de um bloco desativado. Os [ganchos 2D](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/accelerants/radeon_hd/hooks.cpp#L76-L89) também estão comentados.

- O [módulo de descoberta](../native/Renoir.cpp) publica `/dev/misc/probook_gpu` para esse subsistema e para a VGA emulada `1234:1111`. Lê o comando PCI, os tamanhos das regiões BAR e as informações de boot. O [cálculo](../native/Renoir.h) combina os campos de 64 bits e verifica se a imagem completa cabe em BAR0. O relatório omite endereços físicos. O módulo preserva o driver que controla a tela.
- O comando [probook-gpu](../native/GpuProbe.cpp) consulta o driver de tela e o renderizador OpenGL. Desenha e lê um pixel numa janela oculta. Em QEMU, retornou `Framebuffer Driver`, `llvmpipe` e `gpu_gl_pixel ok`. O pixel comprova que o OpenGL funcionou por software. A sonda no HP ainda não foi validada.
- O [gerador de comandos SDMA](../native/Sdma.h) prepara cópias de retângulos BGRA de 32 bits entre duas superfícies lineares independentes. Segue o [formato de cópia SDMA v4 da AMD](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e limita cada pacote a 4 MiB. O [simulador](../tests/sdma_sim.cpp) decodifica e compara byte a byte 68 casos, incluindo Full HD e 4K, mais rejeições de endereços e áreas inválidas.
- A [fila circular SDMA](../native/SdmaRing.h) guarda as cópias em memória simulada. Usa os [pacotes de conclusão do SDMA v4](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e o [alinhamento de lotes](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_ring.c) de 256 palavras de 32 bits. O ponteiro de leitura libera espaço na fila. A conclusão de uma cópia depende de uma confirmação separada, chamada *fence*. A fila recusa novos pedidos quando falta espaço e não reutiliza números de confirmação. O [teste](../tests/sdma_ring.cpp) alterna 1.024 cópias de tela inteira e de áreas parciais. Confere também a passagem de um pacote pelo fim da fila, mil tentativas com a fila cheia e a rejeição de ponteiros inválidos.

O [porte do Firefox 161](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset#L1986-L1990) não cria um contexto BGL para o compositor da janela. A [fonte de sincronização](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset#L2793-L2795) usa software. O teste de WebGL agora desenha um pixel verde e confere sua leitura dentro do navegador. Mesmo um resultado correto pode vir do processador.

## Firmwares da Renoir

A preparação do kit fixa a [versão 20261124 do linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware/-/tree/20261124/amdgpu). O [script de verificação](../tools/check_firmware.py) confere o SHA-256 de cada arquivo e da [licença AMD](https://gitlab.com/kernel-firmware/linux-firmware/-/blob/20261124/LICENSES/LICENSE.amdgpu). Os originais ficam no cache local em `~/.cache/haiku-probook/firmware/`. O pacote `probook_gpu` inclui os dois binários intactos em `/boot/system/data/firmware/probook_gpu/` e o aviso integral em `/boot/system/data/licenses/AMD-Renoir`. A imagem básica não inclui esse pacote.

| Arquivo | Versão no cabeçalho | Carga útil |
| --- | --- | ---: |
| `renoir_sdma.bin` | `00000028` | 17.152 bytes |
| `renoir_vcn.bin` | `08118012` | 406.976 bytes |

O comando `python3 tools/check_firmware.py` exercita o [leitor de cabeçalhos](../native/RenoirFirmware.h) no host com os originais, arquivos trocados, truncados e alterados. A estrutura segue a [definição da AMD](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/amdgpu_ucode.h). O CRC32 cobre os dados a partir do byte 32 no SDMA e do byte 256 no VCN.

Ao iniciar, o [driver do Haiku](../native/Renoir.cpp) abre os dois caminhos fixos, limita o tamanho, valida cabeçalho, versão e CRC32 e libera a área temporária. Cada versão e tamanho são expostos por uma consulta de diagnóstico. Uma falha deixa os dois valores do arquivo correspondente em zero. O teste funciona também com o adaptador virtual. A linha `gpu_firmware` com `uploaded=0` indica que nenhum firmware foi transferido para o dispositivo. A preparação de comandos SDMA continua separada.

## Memória no kernel do Haiku

Desde a versão 0.10.0, o Haiku executa uma preparação local ao carregar o [driver experimental](../native/Renoir.cpp). O Haiku reserva uma área temporária de 148 KiB com páginas fixadas na RAM. O [mapa de memória do kernel](https://github.com/haiku/haiku/blob/16b0cccfee3b22b47cbfbae125d6c5e2bfb3d100/src/system/kernel/vm/vm.cpp#L5360-L5457) descreve os trechos físicos das primeiras 35 páginas. Uma página guarda a tabela e outras 34 representam a fila, a confirmação e dois blocos de 64 KiB. O gerador de comandos e as listas de páginas ficam fora dos blocos mapeados pela tabela.

A [tabela de endereços GART](../native/RenoirGart.h) usa entradas de 64 bits e páginas de 4 KiB. O formato segue os [campos da AMD](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/amdgpu_vm.h#L57-L101), a [máscara de endereço](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/amdgpu_gmc.c#L155-L170) e o [tipo de memória UC em GFX9](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/gmc_v9_0.c#L1772-L1778). A tabela de teste deixa o bit de execução desligado e só permite escrita no destino e na confirmação. Entre os blocos há entradas inválidas. A rotina rejeita sobreposição, endereços desalinhados e intervalos fora de 48 bits.

O [teste do kernel](../native/RenoirStage.h) prepara uma cópia de 128 × 128 pixels e uma atualização de dois quadrados de 16 × 16 em cantos opostos. A atualização parcial representa 2.048 bytes de pixels. A cópia inicial representa 65.536 bytes. O kernel confere os pacotes e as traduções das páginas e libera a área. O número de trechos físicos varia. O relatório mostra apenas contagens e tamanhos.

A [fila SDMA](../native/SdmaRing.h) reserva espaço para o lote inteiro antes de escrever o primeiro pacote. Os dois quadrados compartilham uma confirmação. Com o alinhamento de 1 KiB deste teste, o lote ocupa 1 KiB de comandos. Separados, os dois quadrados ocupariam 2 KiB. A soma dos comandos da cópia inicial e do lote ocupa 2 KiB.

```text
gpu_staging pages=34 runs=35 commands=2048 copy=67584 submitted=0
```

Em Linux, um [consumidor simulado](../tests/gart.cpp) lê os mesmos pacotes, faz a cópia página a página, compara todos os bytes e devolve a confirmação em 35 configurações de memória. O simulador muda toda a origem após a primeira cópia e exige que só os dois quadrados mudem no destino. O [teste da fila](../tests/sdma_ring.cpp) também combina uma cópia Full HD e uma região menor, recusa um lote com o último retângulo inválido e verifica esgotamento de espaço. Esse consumidor só existe nos testes do host.

### Dois quadros Full HD

Na versão 0.15.0 o driver da Renoir consulta também o [segmento MMHUB0](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/renoir_ip_offset.h#L863) na BAR5. Lê [MC_VM_FB_LOCATION_BASE e TOP](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/asic_reg/mmhub/mmhub_1_0_offset.h#L1932-L1935) na mesma página, sem escrever na placa. A AMD descreve [campos de 24 bits](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/asic_reg/mmhub/mmhub_1_0_sh_mask.h#L10041-L10046) em [unidades de 16 MiB](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/mmhub_v1_0.c#L37-L50).

O teste exige que o último bloco coincida com o calculado a partir do primeiro e da capacidade informada pelo NBIF. Se a memória de vídeo incluir o bloco de 4 GiB, a janela simulada começa no bloco seguinte ao fim da memória de vídeo. Essa escolha não garante que o intervalo esteja livre na GPU. Se a leitura falhar ou os valores divergirem, o relatório mostra `gpu_layout unavailable` e o teste Full HD fica desabilitado. O ensaio pequeno continua disponível. A VGA do QEMU usa `source=virtual` e dispensa as leituras MMHUB.

Na imagem experimental, `probook-gpu --full-hd` solicita o ensaio maior. O kernel reserva temporariamente cerca de 16 MiB, prepara os comandos, confere a tradução das páginas e libera a memória. Uma execução bem-sucedida deixa apenas as contagens em cache até o descarregamento do driver. A inicialização e o painel de relatórios não disparam esse ensaio. A automação o executa nos dois boots experimentais.

- Cada quadro de 1920 × 1080 ocupa 8.294.400 bytes em 2.025 páginas. A tabela em oito páginas representa uma janela de 16 MiB. Os quadros, a fila e a confirmação usam 4.052 entradas. As demais ficam inválidas.
- A cópia completa usa dois pacotes de 4.194.304 e 4.100.096 bytes. O segundo lote cobre dois cantos e acrescenta 2.048 bytes de pixels. O campo `copy=8296448` soma os bytes descritos pelos comandos. O campo `submitted=0` indica que a placa não os recebeu.
- O [teste do host](../tests/fullhd.cpp) decodifica as entradas e os comandos separadamente. Ele simula a execução na CPU com 4.060 páginas físicas intercaladas em ordem inversa, confere os dois quadros byte por byte e verifica a confirmação de cada lote.

Na verificação da versão 0.15.0, o kernel do Haiku encontrou 3.228 trechos físicos no boot por USB virtual e 3.168 no NVMe virtual. Ambos prepararam os mesmos 2.048 bytes de comandos. A automação exige que a contagem de trechos esteja entre 1 e 4.060.

### DMA no QEMU

Na versão 0.16.0, o [código de alocação do kernel](../native/PinnedFrame.h) mantém as páginas dos quadros fixas durante o teste e reserva uma segunda área de 32 KiB com [memória fisicamente contígua](https://github.com/haiku/haiku/blob/16b0cccfee3b22b47cbfbae125d6c5e2bfb3d100/headers/os/kernel/OS.h#L71-L77). A consulta ao mapa físico precisa devolver exatamente um trecho para essa área. A [rotina de verificação](../native/RenoirDma.h) confere os extremos de cada página com `pci_ram_address`, rejeita sobreposições com a nova tabela e reconstrói as 4.096 entradas, inclusive as de proteção. A [implementação do Haiku em x86_64](https://github.com/haiku/haiku/blob/16b0cccfee3b22b47cbfbae125d6c5e2bfb3d100/src/add-ons/kernel/bus_managers/pci/pci.cpp#L128-L141) devolve o próprio endereço. Essa conferência sozinha não demonstra que um dispositivo consegue acessar as páginas.

Durante a compilação, o [driver de teste](../native/Edu.cpp) usa o [dispositivo PCI EDU do QEMU](https://www.qemu.org/docs/master/specs/edu.html) com máscara de 32 bits e páginas abaixo de 4 GiB. O Haiku interpreta os pacotes SDMA e solicita transferências lineares ao EDU. O dispositivo virtual tem um buffer de 4 KiB e não interpreta comandos da AMD.

| Dados | Transferências PCI | Verificação no Haiku |
|---|---:|---|
| Tabela contígua de 32 KiB | 16 | Oito idas e voltas de 4 KiB, com comparação de cada byte |
| Última página do quadro | 2 | Cópia de 4.096 bytes e conferência dos demais pixels |
| Final da última linha | 2 | Novo padrão nos últimos 64 bytes e preservação do restante |

O teste verifica cada byte dos dois quadros após cada cópia de pixels. Só os trechos indicados na tabela passam pelo dispositivo. O [teste completo na CPU](../tests/fullhd.cpp) continua conferindo a cópia de todas as páginas e as duas regiões modificadas.

O módulo EDU fica na VM descartável de compilação e não faz parte dos pacotes. Nas imagens finais o ensaio sob demanda termina depois de montar a tabela. `installed=0` indica que ela não foi instalada na GPU. Os endereços permanecem no kernel.

**Limite da sonda da beta 6.** Os endereços físicos da CPU servem para ensaiar a montagem da tabela. Um endereço de DMA pode depender da tradução da IOMMU. A janela de endereços da simulação é fictícia e nenhuma tabela é instalada na Radeon. Para usar a GPU ainda é preciso inicializar o dispositivo, carregar o firmware, estabelecer os mapeamentos de DMA, conectar a fila ao hardware e implementar sincronização e recuperação de falhas. Transferir pixels por SDMA é uma etapa separada da composição do navegador e da decodificação de vídeo. O pacote instalado não expõe envio de comandos, escrita de registradores ou acesso direto à memória de vídeo.

## Laboratório Radeon

A imagem separada `probook-radeon-lab.img` usa [Haiku hrev60317 x86_64](https://download.haiku-os.org/nightly-images/x86_64/) e os pacotes [haiku-amdgpu v0.2](https://github.com/hans2294/haiku-amdgpu/releases/tag/v0.2). O porte incorpora o driver do Linux com uma camada de compatibilidade no próprio Haiku. O [projeto do porte](https://github.com/hans2294/haiku-amdgpu/tree/v0.2#known-problems) relata travamentos, depende de interfaces privadas e restringe a carga a kernels a partir de hrev60102. A beta 6 do ProBook usa a série hrev59866. O porte não foi ativado nas duas imagens dessa série.

**Limite de uso.** A terceira imagem serve para desenvolvimento em mídia separada. A seleção `devices 1636` restringe o porte à Radeon AMD com esse ID. Não filtra o subsistema HP. A inicialização da placa pode falhar ou travar, inclusive antes de salvar um relatório. O [mecanismo de recuperação do porte](https://github.com/hans2294/haiku-amdgpu/tree/v0.2#trying-another-card) depende de gravar o estado de boot e não é garantia em mídia live. Não instale essa imagem no SSD. A validação no QEMU usa discos temporários, sem repasse da placa do host.

### Como reproduzir

1. Execute `python3 tools/probook.py images` e `python3 tools/probook.py verify` para a base normal.
2. Para o RADV instale também Clang com suporte ao alvo Haiku, LLD, LLVM, Meson, Ninja, pkg-config, flex, bison, glslangValidator, spirv-val, Mako, PyYAML e packaging. Para FFmpeg e FFVPX, inclua GNU Make, Perl, NASM, GNU tar com xz e binutils. O FFmpeg do host precisa dos codificadores libx264, libx265, libvpx e libaom. A primeira compilação também baixa cerca de 785 MiB de fontes do Firefox. A compilação foi desenvolvida com Clang 23 e Meson 1.12.1. Ajuste a concorrência com `RADV_JOBS` se necessário. O padrão é seis.
3. Execute `python3 tools/radeon_lab.py` para criar e verificar a terceira imagem. O [manifesto separado](../radeon-lab.json) fixa a revisão e os SHA-256. O processo extrai o firmware das famílias Renoir, Raven e Picasso, mantém as licenças e adiciona o Firefox, a Leitura ProBook e a biblioteca libffi.
4. Consulte `out/radeon-lab/radv-build.log`, `out/radeon-lab/ffmpeg-build.log`, `out/radeon-lab/ffvpx-build.log`, `out/radeon-lab/lab-build.log` e `out/radeon-lab/lab-check.log`. A mídia validada e sua soma ficam em `out/radeon-lab/media/`. Uma falha conserva a mídia anterior. Não misture pacotes de kernel entre as versões.

Para validar as fontes sem montar a imagem, execute `python3 tools/radeon_lab.py --check`. A integração contínua executa esse teste a cada envio. Para atualizar a base de laboratório, confirme a revisão com `git ls-remote https://review.haiku-os.org/haiku refs/tags/hrev60317` usando a tag desejada. Revise também os limites do porte, as versões e as verificações de revisão em `tools/lab-build.sh`, `tools/radv-sysroot.sh` e `tools/radv.py`. A rotina de atualização da beta 6 mantém esse laboratório isolado.

A [adaptação da nightly](../patches/lab/0005-amdi0010-rx.patch) usa a variável de condição que o controlador já mantém por barramento. O simulador verifica perdas de interrupção, cancelamento e atrasos antes da compilação do I²C com as ferramentas e os cabeçalhos da própria nightly. O QEMU não emula os periféricos ELAN do HP.

### O que comprova uma cópia na GPU

[probook-sdma](../native/DrmProbe.cpp) usa a [API pública do libdrm 2.4.134](https://dri.freedesktop.org/libdrm/libdrm-2.4.134.tar.xz) através de `/dev/dri/renderD128`. Sem argumentos, consulta o dispositivo. Com `--library`, confere os símbolos sem abrir a placa. Com `--copy`, pede ao driver três buffers privados para origem, destino e comandos. A operação não muda o modo de vídeo nem escreve no framebuffer. O driver controla as traduções de memória e a sincronização.

O programa aceita somente os pares de dispositivo e motor implementados. A [codificação](../native/SdmaSubmit.h) usa sete palavras por cópia no [SDMA 4 da Renoir](https://github.com/torvalds/linux/blob/v6.16/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c#L2560-L2575). O [SDMA 7 da Navi 48](https://github.com/torvalds/linux/blob/v6.16/drivers/gpu/drm/amd/amdgpu/sdma_v7_0.c#L1760-L1793) usa uma palavra adicional e o bit CPV. O teste espera uma confirmação por lote e compara os 8.294.400 bytes de cada superfície depois da cópia inteira e depois de atualizar dois cantos de 16 × 16.

Na máquina Linux de desenvolvimento, a Navi 48 `1002:7550` passou com os cabeçalhos de sistema e com as declarações usadas na compilação do Haiku. Para repetir no Linux, compile `g++ -std=c++17 -O2 native/DrmProbe.cpp -ldl -o /tmp/probook-sdma` e execute `/tmp/probook-sdma --copy` com o usuário da sessão gráfica.

A versão de laboratório gera automaticamente um arquivo `ProBook-Radeon-*` na área de trabalho. O comando `python3 tools/radeon_lab.py --report caminho-do-arquivo` interpreta uma única coleta e recusa registros de sucesso inconsistentes. A presença de `boot_guard` durante o primeiro minuto pode ser normal. A ausência do dispositivo de renderização resulta em `sdma_exit 77`. Só `sdma_copy ... fences=2 pixels=ok` junto com `sdma_exit 0` confirma as duas cópias nessa máquina. O resultado de SDMA não comprova composição acelerada do Firefox, decodificação VCN ou economia de energia. O [teste de navegador](../tools/lab-web.html) confere a pintura de um Canvas WebGL e a validação de um módulo WebAssembly, inclusive no caminho por software.

### Resultados da versão 0.17.0

| Ambiente | Resultado observado |
|---|---|
| Linux, Navi 48 física | As duas cópias foram confirmadas por SDMA 7. Todos os bytes conferem. |
| Haiku beta 6, QEMU | Quatro boots por USB e NVMe. No Firefox, a amostra em leitura marcou 3,3% de CPU da VM e a página animada marcou 15,6%. O Canvas registrou 60,1 chamadas por segundo. Nenhum dos três vídeos descartou quadros nessa execução. |
| Haiku hrev60317, QEMU | Boot USB, driver de tela básico, OpenGL por softpipe, libdrm carregada, sem dispositivo de renderização AMD. O relatório foi gerado e o monitor identificou a amostra WebGL do Firefox. |
| ProBook, Renoir física | Ainda não medido. Sem confirmação da inicialização do AMDGPU, do painel interno, de SDMA 4 ou do uso da GPU pelo Firefox. |

## Atualização

O [manifesto](../browser.json) fixa o Firefox e 13 dependências adicionais, com SHA-256 do índice e de cada pacote. A imagem experimental substitui as versões da ISO de `gcc_syslibs`, `sqlite` e `libpng16`. As alterações são feitas numa cópia descartável. A imagem básica fica com as bibliotecas originais.

Use `python3 tools/browser.py check` para consultar o índice e `python3 tools/browser.py update` para atualizar o manifesto. A rotina acompanha os nomes já selecionados. Mudanças nas dependências podem exigir revisão da lista e das substituições em `tools/guest.sh`. O índice corrente pode deixar de oferecer uma versão antiga. Os arquivos verificados ficam em `~/.cache/haiku-probook/browser/`. A rotina semanal valida candidatos em QEMU e mantém a adoção sob revisão. No Haiku instalado, atualize o navegador pelo gerenciador de pacotes.

## Vulkan Video na versão 0.18.0

A [receita de compilação original](https://github.com/hans2294/haiku-amdgpu/blob/1803163f444748d9bd59812967ebd21892b3328a/port/mesa-build.sh) usa `-Dvideo-codecs=`. Isso zera as opções que controlam a publicação das extensões de decodificação no RADV. A [compilação local](../tools/radv-build.sh) habilita H.264, H.265, VP9 e AV1. A disponibilidade de cada codec ainda depende do dispositivo, firmware, kernel e filas expostas pelo driver. O projeto preserva as verificações de capacidade da Mesa e não força recursos experimentais por variável de ambiente.

O [preparo do driver](../tools/radv.py) fixa por SHA-256 a Mesa 26.2.6, o libdrm 2.4.134 e o código do porte. Uma VM sem rede exporta os cabeçalhos e as bibliotecas da mesma nightly. A compilação cruzada no Linux produz apenas `libvulkan_radeon.so`. O processo confere as opções efetivas do compilador e a vinculação ao Haiku antes de substituir essa biblioteca no pacote local `mesa_radeon-26.2.6-2`. Os demais componentes da Mesa vêm do pacote original. A imagem beta 6 continua separada.

O [teste nativo de vídeo](../video/README.md) executa automaticamente no laboratório e inclui o resultado no relatório. O modo `--caps` lista quais codecs (`H.264`, `H.265`, `VP9` e `AV1`) o driver expõe em uma fila de decodificação Vulkan Video (`video_caps`). Em seguida, `--decode` verifica um quadro H.264 inicial e três quadros dependentes. O teste usa leitura de volta para comparação e não serve como reprodutor. Esse programa é independente da biblioteca do Firefox introduzida na versão 0.19.0. A confirmação de WebGL ou da cópia SDMA não comprova essa etapa.

A [tabela do driver AMD para Renoir](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/soc15.c#L138-L154) inclui H.264, H.265 e VP9. AV1 precisa de decodificação por software nesse notebook. Habilitar o codec na compilação permite testar outras GPUs compatíveis. O firmware e a presença de uma fila de vídeo compatível ainda precisam ser confirmados no Haiku físico.

### Medições locais

A imagem de laboratório inicializou por USB em QEMU. O teste carregou o Vulkan e o novo RADV, verificou a função de entrada do driver e retornou 77 sem dispositivo AMD. O Firefox executou a cena WebGL com Wasm. O renderizador OpenGL da VM era softpipe.

Na Radeon Navi 48 `1002:7550` em Linux, o teste C++ passou nos quatro quadros com a camada de validação e a verificação de sincronização habilitadas. O RADV local emitiu um aviso de implementação de teste sem conformidade certificada. Separadamente, o [teste do FFmpeg](../tools/check_video.py) comparou os 300 quadros por codec por meio de hashes, inclusive os dois planos de cor. Cada amostra contém cinco segundos em 1920 × 1080 a 60 quadros por segundo.

| Codec | Quadros iguais | CPU por software | CPU com Vulkan Video |
|---|---:|---:|---:|
| H.264 | 300/300 | 647 ms | 45 ms |
| H.265 | 300/300 | 1074 ms | 52 ms |
| VP9 | 300/300 | 649 ms | 49 ms |
| AV1 | 300/300 | 1001 ms | 28 ms |

As colunas de CPU mostram a mediana de três execuções do FFmpeg 9.0.1 sem exibição, em uma etapa separada da comparação de pixels. No caminho Vulkan a imagem permanece na GPU. Esses números são tempo acumulado de CPU do processo. A medição não inclui renderização da página, apresentação, áudio, gasto energético ou aquecimento. A GPU usada no ensaio é diferente da integrada ao notebook.

Para comparar sistemas no mesmo notebook, os dados relevantes são o consumo de memória em repouso, o tempo entre quadros durante rolagem e reprodução, as perdas de quadros, o uso da CPU e do motor de vídeo, a potência e a temperatura estabilizadas. A mesma tela, brilho, taxa de atualização, página original, codec e duração evitam confundir o efeito do modo de leitura com o do sistema operacional. Os testes em VM não permitem classificar o Haiku frente ao Ubuntu ou ao Windows 11.

## Firefox e Vulkan Video na versão 0.19.0

A imagem de laboratório usa o Firefox 161 do HaikuPorts. O pacote ProBook acrescenta `libavcodec.so.63` e `libavutil.so.61` em `/system/apps/Firefox/lib`. A versão 60 do sistema permanece em `/system/lib`. A beta 6 não recebe essas bibliotecas. Os [testes e fontes do FFmpeg modificado](../video/README.md#biblioteca-do-firefox-no-laboratório-0190) estão separados da sonda de quatro quadros.

O [código de integração](../video/firefox/ProBookVideo.h) tenta usar Vulkan Video para H.264, HEVC e VP9 em 4:2:0 de 8 bits. Exige o dispositivo de renderização e a Radeon 1002:1636 no Haiku. No Linux de desenvolvimento também aceita a 1002:7550. Sem dispositivo disponível, a reprodução segue por software. Se a negociação do formato de hardware falhar, o FFmpeg pode escolher o formato de software. Uma falha depois de iniciada a decodificação pode interromper o vídeo. Para forçar a CPU em um processo novo, use `PROBOOK_VIDEO_SOFTWARE=1`. Para diagnóstico, `PROBOOK_VIDEO_TRACE=1` envia ao terminal uma linha por quadro com codec, caminho, dimensões e formato. Ambos ficam desligados por padrão.

A biblioteca usa a [transferência de quadros do FFmpeg](https://ffmpeg.org/doxygen/trunk/hw__decode_8c-example.html) para a RAM. Reaproveita o plano de luminância baixado e separa os componentes de cor do NV12 para que o Firefox receba YUV420P. Essa etapa e a apresentação ainda custam CPU e largura de banda. Composição acelerada e entrega direta de superfícies ao compositor continuam pendentes. Os tempos de CPU da tabela de 0.18.0 excluem essa transferência.

| Teste | Resultado obtido |
|---|---|
| Linux, Radeon Navi 48, biblioteca privada | Os 900 quadros de H.264, H.265 e VP9 em 1080p60 tiveram os mesmos pixels e tempos de apresentação da CPU depois da transferência. |
| Firefox Linux, Navi 48, perfil temporário | H.264 e H.265 registraram 300 quadros Vulkan cada e zero descartes nesta execução. A página leu os pixels finais. |
| Firefox Haiku, QEMU sem Radeon | A biblioteca privada registrou 60 quadros por software de H.264 e 60 de H.265. Os três clipes, incluindo VP9, terminaram e passaram pela leitura dos pixels. O teste também exigiu WebGL e WebAssembly. |
| ProBook físico | Ainda sem medição de uso da VCN, fluidez, temperatura ou autonomia. |

### Prioridade do VP9 em 0.19.0

O VP9 tocou nos dois navegadores sem passar pelo FFmpeg privado. O [porte do HaikuPorts](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset) registra o FFVPX antes do FFmpeg em `CreateContentPDMs`. O [patch opcional](../video/firefox/haiku-vp9.patch) troca a prioridade dos dois para VP9 comum quando ambos iniciaram. Preserva a ordem dos demais módulos, a segunda tentativa com o FFVPX e a preferência original para baixa latência, conteúdo com CDM e pedidos que proíbem hardware.

Para conferir o patch, use os [fontes do Firefox 161.0](https://archive.mozilla.org/pub/firefox/releases/161.0/source/firefox-161.0.source.tar.xz) após aplicar o patchset do HaikuPorts. Execute `python3 tools/check_vp9.py /caminho/firefox-161.0` na raiz deste projeto. O script aplica a mudança em cópias temporárias e compila o trecho de seleção com módulos simulados. A verificação cobre 64 combinações e quatro posições de retomada. A alteração ainda requer uma compilação do Firefox com esse patch adicional e um teste no navegador. O pacote pré-compilado da imagem não inclui a alteração.

## VP9 e memória compartilhada na versão 0.20.0

No laboratório, o [compilador do FFVPX](../tools/ffvpx.py) usa os fontes do Firefox 161.0 e a lista de arquivos do próprio Mozilla para reconstruir apenas `libmozavcodec.so`. A alteração no [registro do FFVPX](../video/firefox/ffvpx.patch) omite os dois decodificadores VP9 internos da enumeração. Assim o Firefox pode selecionar o FFmpeg privado também para VP9. Os codificadores VP9 permanecem disponíveis. O pacote recebe essa biblioteca em uma cópia temporária, preservando o Firefox da beta 6 e o pacote original em cache. O patch opcional de `PDMFactory` de 0.19.0 continua separado.

Para voltar aos decodificadores internos, inicie um processo novo com `PROBOOK_VP9_BUNDLED=1`. A variável `PROBOOK_VIDEO_SOFTWARE=1` desativa Vulkan na biblioteca privada. A mudança na enumeração vale para toda a instância do Firefox, inclusive quando a página usa WebRTC. Os testes de reprodução local não cobrem chamadas, streaming protegido ou todas as variantes do codec.

O [FFmpeg privado](../video/firefox/ProBookVideo.h) mantém na GPU os quadros de referência. Para exibir o resultado, pede ao Firefox uma imagem no formato YUV420P. O download NV12 usa diretamente o destino final da luminância. Uma área temporária reutilizável recebe a cor intercalada, que a CPU separa nos planos U e V da imagem. Se a alocação compartilhada estiver indisponível, o Firefox pode usar a alocação normal do FFmpeg.

Quando o Gecko confirma que recebeu a imagem compartilhada, ele dispensa a cópia posterior de três planos. Em 1920 × 1080 com 8 bits e amostragem 4:2:0, são 3.110.400 bytes visíveis por quadro, ou 186,6 MB de dados por segundo a 60 quadros/s. Esse cálculo exclui preenchimento, transferências internas do driver e composição. A transferência da GPU para memória acessível à CPU continua existindo.

O teste Linux valida a decisão do Gecko pelo registro `FFmpegVideo`, compara os pixels com a CPU e verifica se a área temporária de 1.036.800 bytes é alocada uma vez por clipe Full HD. Um ensaio adicional troca a resolução de VP9 entre 360p, 720p e 360p no mesmo contexto e confere os tempos e planos dos 90 quadros.

## Composição e transferência na versão 0.21.0

**Composição nativa fora da tela.** O modo `probook-video --compose` usa a fila de decodificação H.264 e entrega a imagem NV12 à fila de computação por semáforo. O [shader](../video/compose.comp) lê os dois planos diretamente, converte as cores com coeficientes BT.709 de faixa limitada e mistura uma barra translúcida com progresso variável. O resultado permanece em uma textura RGBA8 local da GPU. Um segundo despacho lê a textura inteira e devolve uma assinatura de 32 bits por linha para conferência. São 4.320 bytes por quadro, contra 8.294.400 bytes caso copiássemos o RGBA inteiro. O teste independente `--decode` continua lendo o NV12 completo para conferir o decodificador.

O relatório automático registra `compose_device`, `compose_result` e `compose_exit`. O código 0 exige as quatro assinaturas esperadas, 77 indica indisponibilidade e 1 indica falha. Esse teste usa uma cena fixa. A textura ainda precisa ser entregue ao compositor real para apresentar a imagem no painel. O teste não mede a taxa de atualização da tela.

**Firefox.** O [FFmpeg privado](../video/firefox/ProBookVulkan.h) pede ao Gecko uma imagem compartilhada YUV420P. O [shader de transferência](../video/split.comp) lê a luminância e a cor intercalada da superfície Vulkan do decodificador e escreve Y, U e V em uma passagem. O shader respeita o espaço entre linhas e o deslocamento de cada plano. Quando a saída é compatível, deixa de existir a área UV de 1.036.800 bytes em 1080p usada pela rotina antiga. A imagem final ainda contém 3.110.400 bytes visíveis por quadro. A quantidade de bytes que atravessa fisicamente o barramento depende do driver e da arquitetura da GPU.

| Registro com `PROBOOK_VIDEO_TRACE=1` | O que ocorre |
| --- | --- |
| `probook_transfer direct` | O driver aceitou importar a alocação. A GPU escreve diretamente nos planos finais, acessíveis à CPU. |
| `probook_transfer staged` | A GPU escreve em memória intermediária reutilizável. A CPU copia os planos prontos para o destino. Foi o caminho observado no Firefox Linux. |
| `probook_scratch` | A rotina antiga alocou espaço para a CPU separar a cor. Continua disponível para formatos de memória incompatíveis. |

A transferência por shader exige um único bloco de destino com planos ordenados e alinhados em 4 bytes, largura múltipla de oito, altura par, imagens amostráveis e suporte a descritores Vulkan por comando. O código confere os limites antes de gravar e aguarda a GPU antes de liberar a imagem. Erros após o envio interrompem a operação. Para comparar em um processo novo, `PROBOOK_VIDEO_CPU_SPLIT=1` mantém a decodificação Vulkan e usa a separação antiga. `PROBOOK_VIDEO_STAGE=1` força o intermediário no caminho por shader. Nenhuma dessas opções altera a frequência de animação do navegador.

**Próxima integração.** O Firefox pré-compilado recebe planos YUV em memória acessível à CPU. Para evitar esse retorno, o decodificador e o compositor do navegador precisam compartilhar a mesma superfície de vídeo com sincronização e controle de vida útil entre os processos. Ainda falta integrar essa entrega ao Gecko no Haiku e a apresentação ao sistema de janelas.

### Troca de resolução em VP9

Ao passar de 360p para 720p e depois para 480p, o FFmpeg podia informar ao Vulkan referências da sessão antiga para um quadro independente. A camada de validação registrou `VUID-vkCmdBeginVideoCodingKHR-slotIndex-07239` e a sequência ampliada reproduziu um encerramento na liberação de uma imagem. O [patch do decodificador](../video/firefox/vulkan.patch) deixa vazia a lista de referências de predição em quadros-chave e quadros exclusivamente intra. O teste passa por 854 × 480, que exige separação pela CPU, e confirma a volta ao shader em 640 × 360 sem reabrir o decodificador.

## Apresentação em 0.22.0

O [apresentador](../video/Present.inc) recebe o quadro NV12 já decodificado, mistura os controles e escreve na imagem BGRA da fila de apresentação Vulkan. O dimensionamento usa a área visível para excluir o preenchimento do vídeo. No Haiku, uma janela de 960 × 540 liga uma `BView` à extensão do porte do Mesa. A janela repassa os avisos `DirectConnected` ao RADV quando a função está disponível. A apresentação usa FIFO. O porte pode copiar os pixels por uma `BBitmap` dependendo do estado da janela e do framebuffer.

O [consumidor do FFmpeg](../video/firefox/Surface.cpp) usa o mesmo dispositivo Vulkan do decodificador. Ele recebe uma referência à imagem, espera o valor do semáforo do FFmpeg e sinaliza o valor seguinte depois da leitura. As vistas dos planos são liberadas após a conclusão do trabalho da GPU. O aplicativo dispensa a conversão intermediária para três planos em RAM e a textura RGBA temporária. A demonstração usa NV12 de 8 bits, BT.709 de faixa limitada, uma imagem multiplanar e um quadro em andamento. Ela não implementa HDR, reprodução com áudio ou composição de conteúdo HTML.

**Na página do Firefox**, o Gecko pré-compilado ainda solicita três planos em memória compartilhada. A [biblioteca privada](../video/firefox/ProBookVulkan.h) agora usa gravações de oito bits no final das linhas quando o dispositivo oferece esse recurso. Assim, larguras como 854 e 426 mantêm a separação de cores na GPU sem modificar o preenchimento. Em dispositivos sem esse recurso, o código conserva a separação por CPU para larguras incompatíveis. Depois de uma recusa de importação, a biblioteca reutiliza o intermediário por mais 59 quadros antes de tentar novamente no mesmo conjunto de imagens.

**Na janela do Firefox**, o [patch do porte Haiku](../video/firefox/haiku-compositor.patch) limita a cópia de pixels às regiões alteradas, recorta as bordas e respeita o passo de cada bitmap. Agrupa as operações de desenho assíncronas antes de sincronizar. Na criação ou mudança de tamanho ainda há uma atualização completa. O patch se aplica ao código-fonte do Firefox 161 após o patchset do HaikuPorts. Requer recompilar o Gecko para entrar no navegador distribuído.

A próxima etapa é levar as referências de vídeo e a sincronização ao compositor do Gecko, incluindo a troca entre processos, a liberação em caso de perda do dispositivo e o retorno ao caminho de software. O consumidor independente já exercita a entrega no mesmo processo. Veja os [resultados](validacao.md#resultados-de-0220).

## Gecko e WebRender em 0.23.0

**Firefox em Linux.** A [biblioteca privada](../tools/firefox_codec.py) passa a usar FFmpeg 9.1 com libdrm. A versão da libavcodec é 63.24.100. Ela supera o mínimo 63.20.101 que o código do Gecko 161 verifica para exportação direta na AMD. Quando o Gecko fornece seu próprio contexto Vulkan, o decodificador conserva a imagem na GPU. O Firefox pode então mapear a saída como DMA-BUF, transmitir o descritor ao compositor e criar as texturas de luminância e crominância no renderizador. Essa opção já existe no Gecko em Linux. A automação a ativa só no perfil de teste.

O [teste](../tools/webrender.py) associa os identificadores das superfícies serializadas pelo processo de decodificação aos importados pelo compositor, contando repetições. Na rota direta exige um objeto DRM com duas camadas por quadro e a confirmação de entrega sem cópia. Verifica se as texturas dos dois planos correspondem entre si e às superfícies importadas. Quadros descartados ou texturas reutilizadas podem reduzir a contagem. A leitura final de 160 × 90 pelo Canvas serve de controle da imagem. Esse método não mede cópias internas do driver ou do servidor de janelas.

**Haiku e Vulkan.** O [mapeamento entre dispositivos](../video/firefox/ProBookExternal.h) da biblioteca privada usa descritores opacos de memória e de semáforo de linha do tempo. O apresentador pede um mapeamento direto, somente para leitura. Ele retém a referência de origem, passa a propriedade da imagem ao consumidor e a devolve depois da leitura. Só aceita NV12 de uma imagem sem uso como referência do decodificador, com GPU, driver e famílias de filas correspondentes. Ambos os dispositivos pertencem ao mesmo processo. Essa prova ainda precisa de transporte entre processos e de um consumidor de textura no Gecko do Haiku. Não há confirmação de suporte a essas extensões no driver do HP.

**Janela do Haiku.** O [patch do Firefox 161](../video/firefox/haiku-compositor.patch) entrega ao SWGL um único bitmap persistente. A janela adia pedidos de redesenho durante a escrita e sincroniza o desenho antes da reutilização dos pixels. Um redimensionamento ainda preserva a parte comum dos bitmaps. O servidor gráfico continua responsável pela apresentação. O patch é aplicado aos fontes no teste isolado. O pacote Firefox do laboratório conserva o libxul do HaikuPorts.

## Superfícies entre processos em 0.25.0

O [apresentador independente](../video/firefox/Surface.cpp) pode criar o processo consumidor antes de inicializar o Vulkan. O processo pai decodifica em uma imagem NV12 e guarda a referência do FFmpeg. O [canal privado](../video/firefox/Transport.h) envia por quadro dois descritores, um de memória e um de semáforo, junto com os [metadados](../video/firefox/ProBookWire.h). O canal é um par de sockets locais sem porta aberta. Aceita somente o programa de teste da mesma compilação.

A biblioteca reconstrói o perfil de vídeo no consumidor. Confere o dispositivo, o driver, as famílias de filas, o tamanho da memória, os limites visíveis e o contador do semáforo. Depois da leitura na GPU, o consumidor libera a imagem e responde com o índice do quadro e o novo contador. O produtor compara a resposta com a linha do tempo do dispositivo antes de reutilizar a imagem. Uma falha no protocolo encerra o ensaio. Há um quadro em trânsito por vez. O custo de importar os objetos e aguardar a confirmação permanece por medir na Renoir.

No caminho normal, nenhuma etapa do aplicativo lê os pixels na CPU. Em outra execução, o consumidor baixa cada quadro e calcula uma assinatura das três componentes visíveis para comparação com a referência por software. O protocolo ainda não usa o IPC do Gecko. Para apresentar no Firefox do Haiku faltam integrar o envio ao decodificador, importar as texturas no WebRender e manter o retorno por software se a GPU falhar.

O [patch da janela](../video/firefox/haiku-compositor.patch) também limita o redesenho de áreas expostas enquanto o SWGL escreve. Acumula os retângulos visíveis e junta essas regiões aos danos do quadro seguinte antes de sincronizar com o servidor gráfico. Preserva o redesenho integral no redimensionamento, na exposição completa e acima de 32 retângulos pendentes. O ensaio compila a classe do porte com esse patch. A imagem ainda conserva o libxul do HaikuPorts.

## Reutilização de superfícies em 0.26.0

O [apresentador](../video/firefox/Surface.cpp) mantém até oito importações no consumidor. A primeira entrega de uma alocação leva os descritores da memória e do semáforo. Nas entregas seguintes da mesma alocação, o produtor envia apenas metadados. A [biblioteca privada](../video/firefox/ProBookExternal.h) atribui um número a cada alocação do decodificador. Reutilizar um endereço, um descritor ou a mesma posição no cache não basta para identificar a imagem.

As duas pontas verificam os dados estáveis do [protocolo](../video/firefox/ProBookWire.h). O consumidor confere o contador de sincronização no dispositivo a cada uso. Ele só confirma a entrega depois de liberar a imagem para o produtor. A troca de tamanho codificado esvazia as referências. Se a alocação superar 8 MiB, a entrega continua com os dois descritores a cada quadro. O limite de 64 MiB vale para as alocações referenciadas pelo cache. O decodificador, o compositor e o driver podem manter recursos adicionais.

## Recuperação do WebRender em 0.26.0

O [patch do SWGL](../video/firefox/haiku-swgl.patch) complementa o [patch da janela](../video/firefox/haiku-compositor.patch). O caminho de software do Firefox tenta escrever no bitmap da janela por meio de `LockBits`. Se uma tentativa falha, pode desenhar em uma superfície temporária e copiar as regiões alteradas. O Firefox 161 condicionava novas tentativas à ausência dessa superfície. A janela podia continuar fazendo essa cópia indefinidamente.

No Haiku, o compositor agora tenta obter acesso direto a cada quadro. Se conseguir, descarta a superfície temporária e libera os pixels pelo método correspondente quando termina de desenhar. Se o alvo continuar inacessível, pode reutilizar a superfície temporária. O patch também solicita um quadro completo depois de falha de mapeamento, cancelamento de desenho, redimensionamento ou retomada.

O [ensaio](../tests/swgl.cpp) usa os métodos do código do Firefox com substitutos para a janela, o alvo de desenho e a rasterização. Para comparar as duas configurações, execute `python3 tools/check_compositor.py --firefox /caminho/firefox-161.0` com os fontes extraídos. A montagem do laboratório usa o mesmo arquivo de fontes do FFVPX e executa a variante Haiku no QEMU. A integração no pacote do navegador ainda requer recompilar o libxul.

## Transferência de vídeo em 0.27.0

O [FFmpeg privado](../video/firefox/ProBookVulkan.h) cria as duas vistas Vulkan dos planos NV12 quando o shader usa a imagem pela primeira vez. O decodificador pode voltar a preencher essa imagem. A trava da alocação protege a publicação do par, sem ficar retida durante o envio de comandos. O FFmpeg destrói as vistas ao liberar a imagem, depois de aguardar as operações pendentes. Imagens externas sem essa garantia recebem vistas temporárias.

Na separação de cores por CPU, quando o Vulkan usa um buffer intermediário, a [rotina de conversão](../video/firefox/ProBookCPU.h) lê os canais de cor diretamente nesse buffer e escreve nos planos U e V finais. Antes, o FFmpeg copiava a cor intercalada para uma área temporária e o conversor lia essa cópia. Em NV12 de 8 bits a 1920 × 1080, o trecho eliminado copiava 1.036.800 bytes visíveis por quadro nessa rota. O plano Y continua sendo copiado. A rota que permite mapear memória do host preserva sua área UV reutilizável.

## Redimensionamento durante o desenho

No Haiku, o alvo de desenho representa a janela inteira. Se a janela muda de tamanho entre o início do quadro e a obtenção do alvo, o [patch do SWGL](../video/firefox/haiku-swgl.patch) devolve o alvo sem apresentar o quadro e pede uma repintura completa. O [teste](../tests/swgl.cpp) simula redução e ampliação antes do acesso aos pixels, com e sem mapeamento direto. Na troca de bitmap, a janela copia a parte comum e preenche com a cor de fundo apenas as faixas novas. Ao encolher nas duas dimensões, dispensa o preenchimento. Para chegar à janela do navegador, as mudanças ainda dependem de recompilar o libxul.

## Cancelamento de quadro no WebRender

Os patches [SWGL](../video/firefox/haiku-swgl.patch) e [da janela](../video/firefox/haiku-compositor.patch) devem ser aplicados juntos. Após cancelamento ou falha de mapeamento, o SWGL devolve o alvo com região vazia e pede uma repintura completa. Como o desenho direto pode ter alterado o bitmap, a janela suspende a apresentação, inclusive se o Haiku pedir a restauração de um trecho. A apresentação volta quando a região desenhada cobre a janela. Os testes exercitam esses métodos fora do libxul instalado.

## Superfícies no decodificador do Firefox em 0.30.0

Com `PROBOOK_VIDEO_BRIDGE=1`, o [FFmpeg privado](../video/firefox/ProBookBridge.h) cria um segundo dispositivo lógico Vulkan quando recebe a primeira imagem NV12 compatível. Os dois dispositivos estão no processo do decodificador. O segundo importa a memória da imagem e o semáforo de linha do tempo por descritores de arquivo. Ele pode consumir a imagem original sem duplicá-la em outra imagem NV12. O cache retém no máximo oito referências de até 8 MiB cada. A reutilização exige identidade da alocação e metadados compatíveis. Uma mudança das dimensões do conjunto de imagens libera as vistas anteriores.

Se o consumidor recusar a importação, o produtor só retoma a superfície se a fila e o contador ainda corresponderem à exportação. A biblioteca desliga essa opção para o fluxo e processa o mesmo quadro localmente. Se não puder confirmar a posse, ela sinaliza erro. O [teste de recusa](../tests/bridge_reject.c) substitui o importador apenas no executável de teste.

O Firefox do Haiku ainda recebe YUV420P na memória do navegador. Para entregar a textura diretamente ao WebRender da página, o Gecko do Haiku precisa importar a superfície no compositor e devolver a posse após o uso. O apresentador independente com `--ipc` testa a troca entre processos. Ele usa a escolha de Vulkan do FFmpeg privado e obtém o quadro de hardware antes da conversão para YUV420P. O ensaio nativo do Gecko com DMA-BUF continua específico do Linux.
