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

## Caminho até a Radeon

O inventário identifica a AMD Renoir `1002:1636`, subsistema HP `103c:8735`. O HP iniciou em 1920 × 1080 com `/dev/graphics/framebuffer`. A entrada do [radeon_hd](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp#L506-L659) está dentro de um bloco desativado. Os [ganchos 2D](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/accelerants/radeon_hd/hooks.cpp#L76-L89) também estão comentados.

- O [módulo de descoberta](../native/Renoir.cpp) publica `/dev/misc/probook_gpu` para esse subsistema e para a VGA emulada `1234:1111`. Lê o comando PCI, os tamanhos das regiões BAR e as informações de boot. O [cálculo](../native/Renoir.h) combina os campos de 64 bits e verifica se a imagem completa cabe em BAR0. O relatório omite endereços físicos. O módulo preserva o driver que controla a tela.
- O comando [probook-gpu](../native/GpuProbe.cpp) consulta o driver de tela e o renderizador OpenGL. Desenha e lê um pixel numa janela oculta. Em QEMU, retornou `Framebuffer Driver`, `llvmpipe` e `gpu_gl_pixel ok`. O pixel comprova que o OpenGL funcionou por software. A sonda no HP ainda não foi validada.
- O [gerador de comandos SDMA](../native/Sdma.h) prepara cópias de retângulos BGRA de 32 bits entre duas superfícies lineares independentes. Segue o [formato de cópia SDMA v4 da AMD](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v4_0.c) e limita cada pacote a 4 MiB. O [simulador](../tests/sdma_sim.cpp) decodifica e compara byte a byte 68 casos, incluindo Full HD e 4K, mais rejeições de endereços e áreas inválidas.

O gerador só roda nos testes. A GPU ainda precisa de inicialização e firmware, mapeamentos próprios, filas de comandos, sincronização e recuperação de falhas antes de receber trabalho. Transferir pixels por SDMA é uma etapa separada da composição do navegador e da decodificação de vídeo. O pacote instalado não expõe envio de comandos, escrita de registradores ou acesso direto à memória de vídeo.

## Atualização

O [manifesto](../browser.json) fixa o Firefox e 13 dependências adicionais, com SHA-256 do índice e de cada pacote. A imagem experimental substitui as versões da ISO de `gcc_syslibs`, `sqlite` e `libpng16`. As alterações são feitas numa cópia descartável. A imagem básica fica com as bibliotecas originais.

Use `python3 tools/browser.py check` para consultar o índice e `python3 tools/browser.py update` para atualizar o manifesto. A rotina acompanha os nomes já selecionados. Mudanças nas dependências podem exigir revisão da lista e das substituições em `tools/guest.sh`. O índice corrente pode deixar de oferecer uma versão antiga. Os arquivos verificados ficam em `~/.cache/haiku-probook/browser/`. A rotina semanal valida candidatos em QEMU e mantém a adoção sob revisão. No Haiku instalado, atualize o navegador pelo gerenciador de pacotes.
