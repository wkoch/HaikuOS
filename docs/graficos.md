# Vídeo e navegação no ProBook 0.10.0

## Firefox no Haiku

A imagem experimental inclui [Firefox nativo do HaikuPorts](https://github.com/haikuports/haikuports/tree/master/www-client/firefox) 161.0-1 para x86_64. **Firefox** abre o perfil habitual. **Firefox Eco** abre o mesmo programa com outro perfil, criado em `~/config/settings/ProBook-Firefox-Eco`. O [lançador](../native/firefox-eco) copia [uma preferência](../native/eco.js) na primeira abertura. Para voltar ao comportamento normal basta abrir Firefox. Para manter os dados do perfil Eco sem o limite, remova a linha de `layout.frame_rate` do seu `user.js` e redefina essa preferência em `about:config`. Os perfis em uma sessão de teste não têm persistência garantida.

![Firefox nativo no Haiku em QEMU durante o teste de vídeo e rolagem](firefox-haiku.png)

## Quanto o perfil Eco economizou

Na versão 0.9.0, o teste executou a mesma página em perfis novos, numa VM Q35 com dois processadores virtuais, 4 GiB e KVM. A VM não tinha placa de rede. O [servidor de teste](../tools/webtest.py) escuta apenas no endereço de loopback dentro da VM. A [página](../tools/web.html) instancia WebAssembly, confere um pixel do Canvas, reproduz um vídeo VP8 local de um segundo e examina o quadro decodificado. Depois desenha texto em movimento por quatro segundos. Os três ensaios criaram também um contexto WebGL. O log do Firefox registrou um aviso de argumentos `B_ARGV_RECEIVED` na abertura pela linha de comando. As duas janelas carregaram a página e devolveram resultados mesmo com esse aviso.

| Ordem dos perfis | CPU da VM com Firefox | CPU da VM com Eco | Atualizações por segundo, normal / Eco |
| --- | ---: | ---: | ---: |
| Normal primeiro | 22,9% | 16,0% | 60,4 / 30,3 |
| Normal primeiro, verificação integrada | 22,8% | 12,4% | 60,2 / 30,1 |
| Eco primeiro | 23,4% | 13,5% | 60,4 / 30,3 |

A média das três medições caiu de 23,0% para 14,0%. O cálculo usa a diferença do tempo ativo dos dois processadores virtuais dividida pelo tempo decorrido e pelo número de processadores. Inclui os serviços do Haiku. A taxa mede chamadas de `requestAnimationFrame`. A medição começa depois do vídeo e cobre apenas o desenho em Canvas. A carga de uma página real, a autonomia, o desempenho do Ryzen, chamadas de vídeo, conteúdo com DRM e compatibilidade de sites continuam sem medição.

## Reprodução em 1080p

O [gerador](../tools/video_samples.py) usa o FFmpeg do host para codificar a mesma cena de teste em H.264, VP9 e AV1. São cinco segundos sem som a 1920 × 1080 e 30 quadros por segundo, com taxa alvo de 4 Mbit/s. O Firefox recebe o arquivo inteiro antes da medição, exibe o vídeo em uma janela de até 960 pixels CSS de largura e lê uma amostra do último quadro. O contador de CPU abrange o início da reprodução e a leitura final. O teste de rolagem tem seu próprio intervalo.

Em dois ensaios, o Firefox informou 150 quadros e zero descartes para cada formato nos dois perfis. As medições abaixo incluem o trabalho do sistema operacional da VM. Na segunda rodada, o teste de WebGL também conferiu a cor do pixel lido.

| Formato | Firefox 1 | Eco 1 | Firefox 2 | Eco 2 |
| --- | ---: | ---: | ---: | ---: |
| H.264 em MP4 | 19,5% | 16,1% | 20,4% | 16,8% |
| VP9 em WebM | 20,3% | 16,6% | 20,1% | 16,9% |
| AV1 em WebM | 21,0% | 16,5% | 20,4% | 16,9% |

A validação exige que o vídeo termine, informe 150 quadros e devolva pixels com conteúdo. Os descartes ficam registrados no relatório da VM em `out/checks/probook-i2c-nvme.txt`. O teste não garante a reprodução de transmissões protegidas ou de vídeo a 60 fps.

## Vídeo e WebGL no Firefox da versão 0.10.0

O [teste local](../tools/web.html) envia o último quadro do vídeo VP8 de 160 × 90 pixels para uma textura WebGL. Compila os shaders, desenha dois triângulos e lê de volta os 14.400 pixels. Compara os canais RGB com a imagem que o Canvas 2D recebeu do mesmo vídeo. O limite é uma diferença absoluta média de 4 níveis por canal na escala de 0 a 255. Os dois perfis registraram **0,242** no QEMU. O teste avalia a transferência e o desenho do quadro, inclusive quando a implementação usa a CPU.

Na rodada com esse teste, cada vídeo Full HD de cinco segundos completou 150 quadros e o Firefox informou zero descartes. A tabela registra uma medição da CPU da VM por perfil, sem incorporar os ensaios anteriores.

| Atividade | Firefox | Firefox Eco |
| --- | ---: | ---: |
| Texto em movimento no Canvas | 21,7% | 11,8% |
| H.264 | 20,1% | 16,0% |
| VP9 | 20,8% | 16,0% |
| AV1 | 21,1% | 16,8% |

A página também consultou as interfaces `VideoDecoder`, `MediaSource` e `getUserMedia`. As três estavam disponíveis nos dois perfis. O Firefox criou uma oferta WebRTC com áudio e vídeo para recepção. A página não pediu acesso aos dispositivos, não iniciou uma conexão e não transmitiu dados. Esses resultados ainda deixam em aberto o uso da câmera, do microfone, das chamadas entre participantes e de serviços de streaming específicos.

## Caminho até a Radeon

O inventário identifica a AMD Renoir `1002:1636`, subsistema HP `103c:8735`. O HP iniciou em 1920 × 1080 com `/dev/graphics/framebuffer`. A entrada do [radeon_hd](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp#L506-L659) está dentro de um bloco desativado. Os [ganchos 2D](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/accelerants/radeon_hd/hooks.cpp#L76-L89) também estão comentados.

- O [módulo de descoberta](../native/Renoir.cpp) publica `/dev/misc/probook_gpu` para esse subsistema e para a VGA emulada `1234:1111`. Lê o comando PCI, os tamanhos das regiões BAR e as informações de boot. O [cálculo](../native/Renoir.h) combina os campos de 64 bits e verifica se a imagem completa cabe em BAR0. O relatório omite endereços físicos. O módulo preserva o driver que controla a tela.
- O comando [probook-gpu](../native/GpuProbe.cpp) consulta o driver de tela e o renderizador OpenGL. Desenha e lê um pixel numa janela oculta. Em QEMU, retornou `Framebuffer Driver`, `llvmpipe` e `gpu_gl_pixel ok`. O pixel comprova que o OpenGL funcionou por software. A sonda no HP ainda não foi validada.
- O [gerador de comandos SDMA](../native/Sdma.h) prepara cópias de retângulos BGRA de 32 bits entre duas superfícies lineares independentes. Segue o [formato de cópia SDMA v4 da AMD](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e limita cada pacote a 4 MiB. O [simulador](../tests/sdma_sim.cpp) decodifica e compara byte a byte 68 casos, incluindo Full HD e 4K, mais rejeições de endereços e áreas inválidas.
- A [fila circular SDMA](../native/SdmaRing.h) guarda as cópias em memória simulada. Usa os [pacotes de conclusão do SDMA v4](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e o [alinhamento de lotes](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_ring.c) de 256 palavras de 32 bits. O ponteiro de leitura libera espaço na fila. A conclusão de uma cópia depende de uma confirmação separada, chamada *fence*. A fila recusa novos pedidos quando falta espaço e não reutiliza números de confirmação. O [teste](../tests/sdma_ring.cpp) alterna 1.024 cópias de tela inteira e de áreas parciais. Confere também a passagem de um pacote pelo fim da fila, mil tentativas com a fila cheia e a rejeição de ponteiros inválidos.

O [porte do Firefox 161](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset#L1986-L1990) não cria um contexto BGL para o compositor da janela. A [fonte de sincronização](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset#L2793-L2795) usa software. O teste de WebGL agora desenha um pixel verde e confere sua leitura dentro do navegador. Mesmo um resultado correto pode vir do processador.

O comando `python3 tools/check_firmware.py` baixa em um diretório temporário os arquivos da [Renoir no linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware/-/tree/main/amdgpu). A rotina confere o SHA-256 e testa o [leitor de cabeçalhos](../native/RenoirFirmware.h) com as imagens originais, truncadas e alteradas. A estrutura segue a [definição da AMD](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_ucode.h). Para os dois binários fixados no script, o CRC32 corresponde aos dados desde o byte 32 no SDMA e desde o byte 256 no VCN. A carga útil mede 17.152 bytes no SDMA e 406.976 bytes no VCN. Esses arquivos não entram na imagem nem são carregados na placa.

## Memória no kernel do Haiku

A versão 0.10.0 executa uma preparação local ao carregar o [driver experimental](../native/Renoir.cpp). O Haiku reserva uma área temporária de 148 KiB com páginas fixadas na RAM. O [mapa de memória do kernel](https://github.com/haiku/haiku/blob/16b0cccfee3b22b47cbfbae125d6c5e2bfb3d100/src/system/kernel/vm/vm.cpp#L5360-L5457) descreve os trechos físicos das primeiras 35 páginas. Uma página guarda a tabela e outras 34 representam a fila, a confirmação e dois blocos de 64 KiB. As duas últimas páginas da área são de uso exclusivo do gerador de comandos.

A [tabela de endereços GART](../native/RenoirGart.h) usa entradas de 64 bits e páginas de 4 KiB. O formato segue os [campos da AMD](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/amdgpu_vm.h#L57-L101), a [máscara de endereço](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/amdgpu_gmc.c#L155-L170) e o [tipo de memória UC em GFX9](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/gmc_v9_0.c#L1772-L1778). A tabela de teste deixa o bit de execução desligado e só permite escrita no destino e na confirmação. Entre os blocos há entradas inválidas. A rotina rejeita sobreposição, endereços desalinhados e intervalos fora de 48 bits.

O [teste do kernel](../native/RenoirStage.h) monta o comando SDMA para uma superfície de 128 × 128 pixels, confere as traduções das páginas e libera a área. Em uma rodada no QEMU, o mapa da área de teste tinha 35 trechos no boot USB e 34 no NVMe. A quantidade pode variar. O relatório expõe apenas contagens e tamanhos.

```text
gpu_staging pages=34 runs=35 commands=1024 copy=65536 submitted=0
```

Em Linux, um [consumidor simulado](../tests/gart.cpp) lê os mesmos pacotes, faz a cópia página a página, compara todos os bytes e devolve a confirmação em 35 configurações de memória. Esse consumidor só existe nos testes do host.

**Limite atual.** Os endereços físicos da CPU servem para ensaiar a montagem da tabela. Um endereço de DMA pode depender da tradução da IOMMU. A janela de endereços da simulação é fictícia e nenhuma tabela é instalada na Radeon. Para usar a GPU ainda é preciso inicializar o dispositivo, carregar o firmware, estabelecer os mapeamentos de DMA, conectar a fila ao hardware e implementar sincronização e recuperação de falhas. Transferir pixels por SDMA é uma etapa separada da composição do navegador e da decodificação de vídeo. O pacote instalado não expõe envio de comandos, escrita de registradores ou acesso direto à memória de vídeo.

## Atualização

O [manifesto](../browser.json) fixa o Firefox e 13 dependências adicionais, com SHA-256 do índice e de cada pacote. A imagem experimental substitui as versões da ISO de `gcc_syslibs`, `sqlite` e `libpng16`. As alterações são feitas numa cópia descartável. A imagem básica fica com as bibliotecas originais.

Use `python3 tools/browser.py check` para consultar o índice e `python3 tools/browser.py update` para atualizar o manifesto. A rotina acompanha os nomes já selecionados. Mudanças nas dependências podem exigir revisão da lista e das substituições em `tools/guest.sh`. O índice corrente pode deixar de oferecer uma versão antiga. Os arquivos verificados ficam em `~/.cache/haiku-probook/browser/`. A rotina semanal valida candidatos em QEMU e mantém a adoção sob revisão. No Haiku instalado, atualize o navegador pelo gerenciador de pacotes.
