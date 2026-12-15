# Vídeo e navegação no ProBook 0.9.0

## Firefox no Haiku

A imagem experimental inclui [Firefox nativo do HaikuPorts](https://github.com/haikuports/haikuports/tree/master/www-client/firefox) 161.0-1 para x86_64. **Firefox** abre o perfil habitual. **Firefox Eco** abre o mesmo programa com outro perfil, criado em `~/config/settings/ProBook-Firefox-Eco`. O [lançador](../native/firefox-eco) copia [uma preferência](../native/eco.js) na primeira abertura. Para voltar ao comportamento normal basta abrir Firefox. Para manter os dados do perfil Eco sem o limite, remova a linha de `layout.frame_rate` do seu `user.js` e redefina essa preferência em `about:config`. Os perfis em uma sessão de teste não têm persistência garantida.

![Firefox nativo no Haiku em QEMU durante o teste de vídeo e rolagem](firefox-haiku.png)

## Quanto o perfil Eco economizou

O teste executou a mesma página em perfis novos, numa VM Q35 com dois processadores virtuais, 4 GiB e KVM. A VM não tinha placa de rede. O [servidor de teste](../tools/webtest.py) escuta apenas no endereço de loopback dentro da VM. A [página](../tools/web.html) instancia WebAssembly, confere um pixel do Canvas, reproduz um vídeo VP8 local de um segundo e examina o quadro decodificado. Depois desenha texto em movimento por quatro segundos. Os três ensaios criaram também um contexto WebGL. O log do Firefox registrou um aviso de argumentos `B_ARGV_RECEIVED` na abertura pela linha de comando. As duas janelas carregaram a página e devolveram resultados mesmo com esse aviso.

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

## Caminho até a Radeon

O inventário identifica a AMD Renoir `1002:1636`, subsistema HP `103c:8735`. O HP iniciou em 1920 × 1080 com `/dev/graphics/framebuffer`. A entrada do [radeon_hd](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp#L506-L659) está dentro de um bloco desativado. Os [ganchos 2D](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/accelerants/radeon_hd/hooks.cpp#L76-L89) também estão comentados.

- O [módulo de descoberta](../native/Renoir.cpp) publica `/dev/misc/probook_gpu` para esse subsistema e para a VGA emulada `1234:1111`. Lê o comando PCI, os tamanhos das regiões BAR e as informações de boot. O [cálculo](../native/Renoir.h) combina os campos de 64 bits e verifica se a imagem completa cabe em BAR0. O relatório omite endereços físicos. O módulo preserva o driver que controla a tela.
- O comando [probook-gpu](../native/GpuProbe.cpp) consulta o driver de tela e o renderizador OpenGL. Desenha e lê um pixel numa janela oculta. Em QEMU, retornou `Framebuffer Driver`, `llvmpipe` e `gpu_gl_pixel ok`. O pixel comprova que o OpenGL funcionou por software. A sonda no HP ainda não foi validada.
- O [gerador de comandos SDMA](../native/Sdma.h) prepara cópias de retângulos BGRA de 32 bits entre duas superfícies lineares independentes. Segue o [formato de cópia SDMA v4 da AMD](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e limita cada pacote a 4 MiB. O [simulador](../tests/sdma_sim.cpp) decodifica e compara byte a byte 68 casos, incluindo Full HD e 4K, mais rejeições de endereços e áreas inválidas.
- A [fila circular SDMA](../native/SdmaRing.h) guarda as cópias em memória simulada. Usa os [pacotes de conclusão do SDMA v4](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e o [alinhamento de lotes](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_ring.c) de 256 palavras de 32 bits. O ponteiro de leitura libera espaço na fila. A conclusão de uma cópia depende de uma confirmação separada, chamada *fence*. A fila recusa novos pedidos quando falta espaço e não reutiliza números de confirmação. O [teste](../tests/sdma_ring.cpp) alterna 1.024 cópias de tela inteira e de áreas parciais. Confere também a passagem de um pacote pelo fim da fila, mil tentativas com a fila cheia e a rejeição de ponteiros inválidos.

O [porte do Firefox 161](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset#L1986-L1990) não cria um contexto BGL para o compositor da janela. A [fonte de sincronização](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/patches/firefox-161.0.patchset#L2793-L2795) usa software. O teste de WebGL agora desenha um pixel verde e confere sua leitura dentro do navegador. Mesmo um resultado correto pode vir do processador.

O comando `python3 tools/check_firmware.py` baixa em um diretório temporário os arquivos da [Renoir no linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware/-/tree/main/amdgpu). A rotina confere o SHA-256 e testa o [leitor de cabeçalhos](../native/RenoirFirmware.h) com as imagens originais, truncadas e alteradas. A estrutura segue a [definição da AMD](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_ucode.h). Para os dois binários fixados no script, o CRC32 corresponde aos dados desde o byte 32 no SDMA e desde o byte 256 no VCN. A carga útil mede 17.152 bytes no SDMA e 406.976 bytes no VCN. Esses arquivos não entram na imagem nem são carregados na placa.

O gerador de comandos e a fila só rodam nos testes. Para usar a GPU ainda é preciso inicializar o dispositivo, carregar o firmware, mapear a memória, conectar a fila ao hardware e implementar sincronização e recuperação de falhas. Transferir pixels por SDMA é uma etapa separada da composição do navegador e da decodificação de vídeo. O pacote instalado não expõe envio de comandos, escrita de registradores ou acesso direto à memória de vídeo.

## Atualização

O [manifesto](../browser.json) fixa o Firefox e 13 dependências adicionais, com SHA-256 do índice e de cada pacote. A imagem experimental substitui as versões da ISO de `gcc_syslibs`, `sqlite` e `libpng16`. As alterações são feitas numa cópia descartável. A imagem básica fica com as bibliotecas originais.

Use `python3 tools/browser.py check` para consultar o índice e `python3 tools/browser.py update` para atualizar o manifesto. A rotina acompanha os nomes já selecionados. Mudanças nas dependências podem exigir revisão da lista e das substituições em `tools/guest.sh`. O índice corrente pode deixar de oferecer uma versão antiga. Os arquivos verificados ficam em `~/.cache/haiku-probook/browser/`. A rotina semanal valida candidatos em QEMU e mantém a adoção sob revisão. No Haiku instalado, atualize o navegador pelo gerenciador de pacotes.
