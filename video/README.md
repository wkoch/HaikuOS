# Decodificação H.264 via Vulkan Video

O [programa do laboratório](Decode.cpp) usa uma sessão de decodificação, uma fila de vídeo, duas posições de referência e uma imagem NV12 distinta para a saída. Faz a sincronização com a fila de cópia por semáforo. Ao final de cada quadro aguarda uma cerca e confere o CRC-32 dos dois planos visíveis, inclusive a cor. O quadro codificado tem 1920 × 1088 pixels. A área exibida mede 1920 × 1080.

O programa só aceita a amostra incorporada. A primeira imagem é independente (IDR). As três seguintes são preditivas (P), com uma referência anterior cada. O perfil é Constrained Baseline 4.2. A chamada de decodificação segue a [especificação de vídeo do Vulkan](https://docs.vulkan.org/spec/latest/chapters/videocoding.html). O retorno 0 de `--decode` exige que todos os quadros confiram. O retorno 77 indica indisponibilidade. O retorno 1 indica falha de execução ou divergência. O modo `--caps` informa em `video_caps` quais codecs (`h264`, `h265`, `vp9`, `av1`) o driver expõe em uma fila de decodificação. `--library` verifica o carregador e, no Haiku, a biblioteca RADV. O carregamento por si só não comprova a decodificação.

A amostra [scroll.h264](scroll.h264) foi gerada localmente com FFmpeg 9.0.1. Este comando documenta a origem. Uma versão diferente do codificador pode gerar outro arquivo. O projeto fixa os bytes por SHA-256 e forma o cabeçalho C++ em [vulkan_video.py](../tools/vulkan_video.py). Uma troca exige revisar os parâmetros de sequência, imagem e referências no código e recalcular os CRCs por software.

```sh
ffmpeg -f lavfi -i 'color=c=blue:size=1920x1080:rate=60,drawbox=x=250:y=50:w=200:h=80:color=orange:t=fill,scroll=horizontal=0.01' \
  -frames:v 4 -c:v libx264 -threads 1 -profile:v baseline -level 4.2 \
  -x264-params 'ref=1:bframes=0:scenecut=0:aud=1:qp=18' -f h264 scroll.h264
```

## Validação em Linux

Na raiz do projeto, com uma GPU compatível, o comando abaixo recompila o mesmo teste do Haiku usando os cabeçalhos fixados. A seleção física é limitada à AMD 1636 no Haiku e às AMD 1636 e 7550 em Linux. A seleção exclui drivers de software. A validação só consulta o dispositivo por APIs Vulkan.

```sh
python3 tools/check_video.py --native
```

O segundo teste usa o FFmpeg com suporte a Vulkan Video. Gera os clipes com libx264, libx265, libvpx e libaom. Exige suporte aos quatro codecs no computador de desenvolvimento. É independente do teste incorporado.

```sh
python3 tools/check_video.py
```

Compara todos os quadros contra o decodificador por software em YUV420P. Em outra execução, mede a mediana de três passagens de cada caminho sem leitura de volta dos pixels, usando a soma de tempo de usuário e de sistema informada pelo FFmpeg. A saída de vídeo é descartada e os clipes são processados sem esperar pelo relógio de reprodução. Esses tempos excluem composição e apresentação e não medem autonomia nem temperatura.

## Biblioteca do Firefox no laboratório 0.19.0

A consulta de capacidades agora usa apenas as funções Vulkan de enumeração necessárias. O relatório separa `video_caps_device` e `video_caps_exit` da identificação `video_device` e do resultado `video_exit` da decodificação. O código 0 da consulta significa que a enumeração terminou, inclusive se todos os indicadores forem zero. O código 77 indica indisponibilidade e 1 indica falha. O leitor ainda aceita relatórios anteriores.

Para reproduzir a comparação dos quadros que chegam ao navegador, instale compilador C, GNU Make, NASM, Perl, Git, binutils, pkg-config, os cabeçalhos do libdrm (libdrm-dev) e FFmpeg com os codificadores indicados acima. Use uma Radeon compatível e uma versão do Firefox Linux que carregue libavcodec 63. O executável deve permitir carregar as bibliotecas do diretório temporário.

```sh
python3 tools/firefox_codec.py --firefox /usr/bin/firefox
```

O [teste em C](../tests/firefox_video.c) confere dimensões, tempos e os três planos visíveis de cada quadro com a mesma biblioteca em modo software e em modo Vulkan. A opção `--firefox` também abre um perfil temporário por clipe MP4, sem alterar o perfil pessoal. O [teste de reprodução](../tools/firefox_playback.py) serve apenas uma página e um vídeo pela interface local, confere 300 registros de decodificação Vulkan, lê pixels finais e informa os descartes medidos pela página. Decodificar todos os quadros permite que alguns ainda sejam descartados na apresentação.

A [compilação](../tools/firefox_codec.py) fixa o [FFmpeg 9.1](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz) por SHA-256. As alterações estão em [ffmpeg.patch](firefox/ffmpeg.patch) e [ProBookVideo.h](firefox/ProBookVideo.h). As duas bibliotecas são dinâmicas e usam LGPL 2.1 ou posterior. O pacote inclui a licença em `data/licenses/FFmpeg-LGPL`. Ao redistribuir a imagem, disponibilize também o código-fonte correspondente, as modificações e o [script de compilação](../tools/firefox-codec.sh). Ao atualizar o Firefox ou o FFmpeg, confira a ABI carregada e repita os testes de software e hardware.

## FFVPX e VP9 em 0.20.0

O teste completo em Linux usa uma cópia temporária do diretório do Firefox. O executável e o perfil do usuário permanecem intactos. Além dos requisitos anteriores, instale Clang, LLVM com `llvm-strip`, GNU tar com xz e libvpx.so.12. Use uma instalação compatível com o FFVPX 63, com `libxul.so`, `libmozavcodec.so`, `libmozavutil.so` e `libgkcodecs.so` junto do executável.

```sh
python3 tools/firefox_codec.py --firefox /usr/bin/firefox --ffvpx
```

O [script](../tools/ffvpx.py) verifica os hashes do [Firefox 161.0](https://archive.mozilla.org/pub/firefox/releases/161.0/source/firefox-161.0.source.tar.xz) e, na compilação para Haiku, dos [cabeçalhos libvpx 1.13.1](https://github.com/webmproject/libvpx/tree/v1.13.1). Antes de mudar a versão do pacote do laboratório, revise esses hashes, a lista de objetos x86_64, as bibliotecas extraídas em `radv-sysroot.sh` e as versões exigidas por `lab-build.sh`. A compilação rejeita divergência nos nomes dos símbolos exportados. No Linux também compara as listas de codecs com e sem `PROBOOK_VP9_BUNDLED=1`.

Para distribuir a biblioteca modificada, mantenha os avisos e as licenças do FFVPX e dav1d. Disponibilize as fontes correspondentes, o [patch](firefox/ffvpx.patch) e a receita de compilação. O teste com `--ffvpx` usa apenas clipes locais. Veja [os limites das medições](../docs/graficos.md#vp9-e-memória-compartilhada-na-versão-0200).

## Composição e transferência em 0.21.0

Instale também `glslangValidator` e `spirv-val` no host. A compilação gera e valida o SPIR-V de [compose.comp](compose.comp) e [split.comp](split.comp) antes de incorporar os shaders nos binários. O teste nativo usa [Compose.inc](Compose.inc). A biblioteca do Firefox inclui [vulkan.patch](firefox/vulkan.patch) e [ProBookVulkan.h](firefox/ProBookVulkan.h) no libavutil da mesma compilação privada. Mantenha juntos o libavutil e o libavcodec modificados.

```sh
python3 tools/check_video.py --native
python3 tools/firefox_codec.py --firefox /usr/bin/firefox --ffvpx --measure-transfer
```

O primeiro comando recompõe os quatro quadros em software e calcula as assinaturas esperadas antes de testar a GPU. A assinatura de cada linha usa FNV-1a sobre palavras RGBA de 32 bits e o resultado final usa CRC-32 sobre as 1.080 assinaturas em ordem little-endian. O relatório de composição evita uma cópia integral para a CPU. O modo independente de decodificação mantém a comparação do NV12.

O segundo comando compara os planos e os tempos dos quadros decodificados com a referência por software. Exercita a separação antiga e os dois caminhos Vulkan, incluindo linhas com preenchimento e sentinelas antes e depois da imagem. Também troca resoluções em VP9 e verifica a entrega ao Firefox. O registro do Gecko confirma a imagem compartilhada. A contagem de gravações diretas ou intermediárias vem do próprio FFmpeg.

A opção `--measure-transfer` mede o tempo de CPU do processo de teste com os mesmos 300 quadros VP9. Alterna a ordem de execução, descarta o primeiro par e calcula a mediana de cinco pares por tipo de alocação. Reutiliza uma imagem privada ou uma região Linux `MAP_SHARED`. A medição inclui abertura, decodificação e entrega, sem calcular os hashes de pixels e sem desenhar a página. O resultado depende da memória que o driver consegue importar. Consulte os [limites da integração](../docs/graficos.md#composição-e-transferência-na-versão-0210).

A rotina `python3 tools/check_video.py --reference` verifica as referências por software no CI, inclusive em máquinas sem Vulkan. A sequência adaptativa do teste Linux percorre 360p, 720p, 360p, 480p, 240p e 360p em 180 quadros. O [patch Vulkan](firefox/vulkan.patch) também modifica o tratamento de referências VP9 no libavcodec. Em uma máquina com as camadas Khronos instaladas, use `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_VALIDATE_SYNC=1 python3 tools/firefox_codec.py` para verificar as operações Vulkan sem incluir o navegador nas medições.

## Superfícies do FFmpeg

A opção `--surfaces` exercita o [apresentador independente](firefox/Surface.cpp) no Linux junto com as verificações da biblioteca e do navegador. O teste exige uma Radeon compatível, Vulkan Video, superfícies sem janela e suporte a imagens de armazenamento BGRA. A execução do Firefox usa uma cópia temporária.

```sh
python3 tools/firefox_codec.py --firefox /usr/bin/firefox --ffvpx --surfaces
python3 tools/check_compositor.py
```

A primeira rotina compara a ordem, os tempos e as dimensões de cada superfície com a referência por software. Rejeita um retorno pela transferência YUV do navegador. A verificação dos pixels decodificados ocorre separadamente nos ensaios de transferência. O modo `--compose` continua verificando a composição RGBA em quatro quadros conhecidos. O modo `--present` usa o mesmo algoritmo e escreve diretamente na imagem adquirida. Ele confirma a entrega à fila e dispensa o retorno de pixels para calcular hashes.

A segunda rotina baixa o patchset do Firefox 161 fixado por revisão e SHA-256, aplica [haiku-compositor.patch](firefox/haiku-compositor.patch) ao arquivo original e compila a classe alterada com [objetos de teste](../tests/firefox_compositor.cpp). Ela mede os bytes copiados e testa recorte, regiões vazias, redimensionamento, falhas de alocação, desenho concorrente e encerramento durante a escrita. Para uma compilação completa, aplique `git apply /caminho/para/haiku-compositor.patch` na raiz do código do Firefox já preparado pelo HaikuPorts, antes de compilar o Gecko.

### Exportação direta no Firefox em Linux

Use também Weston com os módulos headless, GL e kiosk-shell (testado com Weston 16), um Firefox com o suporte Vulkan do Gecko e acesso a uma Radeon pelo DRM. Para executar as duas comparações juntas, use

```sh
python3 tools/firefox_codec.py --firefox /usr/bin/firefox --ffvpx --surfaces --webrender --bridge --metrics out/playback.json
```

- `--metrics` acrescenta uma passagem por software antes da adaptativa no Firefox sem janela. Confere os pixels finais dentro de cada par. O arquivo de saída registra medidas de CPU, temporização, RAM e sensores disponíveis. Veja [como interpretar as unidades e as limitações](../docs/eficiencia.md).
- `--bridge` inclui uma passagem extra pelo Firefox com dois dispositivos lógicos na mesma GPU. A matriz `bridge` registra as importações e reutilizações. O destino final ainda é a memória do navegador. Com `--surfaces`, o teste VP9 também simula uma recusa de importação e confere os 300 quadros com a referência.
- `--webrender` abre uma sessão Wayland temporária para cada passagem e usa o executável original do Firefox. O perfil descartável ativa a decodificação Vulkan e a preferência pelo FFmpeg do sistema, que aponta para as bibliotecas locais. Alterna `media.hardware-video-decoding-vulkan.direct-export.enabled` e compara o último quadro. O [verificador](../tools/webrender.py) requer os registros detalhados de FFmpegVideo e Dmabuf no formato do Firefox 162. A ausência dos marcadores impede confirmar a rota. Um WebM adicional reúne seis segmentos VP9 sem recodificação. A página observa as dimensões via `requestVideoFrameCallback` e o teste compara a sequência com os registros do decodificador.
- `--minute-vp9 out/minuto.json` compara exportação direta e cópia de um único fluxo VP9 Full HD de 60 segundos no Gecko nativo do Linux. O teste exige 3.600 importações por rota, uma notificação de apresentação a partir dos 42 segundos e assinaturas finais iguais. Grave as medições em arquivo separado para manter a comparação dos clipes curtos. Para testar o mesmo fluxo no Firefox da imagem I²C em QEMU, use `PROBOOK_MINUTE_VP9=1 python3 tools/probook.py verify-browser`. Ambos os testes usam uma página local e um arquivo contínuo, sem rede externa.
- `--surfaces` testa o apresentador fora do navegador. Além do caso com um dispositivo, ele importa a memória e o semáforo em outro dispositivo lógico da mesma GPU e [reutiliza as importações](../docs/graficos.md#reutilização-de-superfícies-em-0260) entre processos. A passagem de verificação faz uma leitura separada para comparar todos os pixels visíveis com a saída por software. O ensaio inclui mudanças de resolução em VP9 e repete a apresentação e a verificação com o [consumidor em outro processo](../docs/graficos.md#superfícies-entre-processos-em-0250).

- `--measure-ipc` inclui `--surfaces` e mede VP9 Full HD no apresentador Linux. Execute `python3 tools/firefox_codec.py --measure-ipc`. O teste faz uma passagem de aquecimento por rota e alterna a ordem em seis pares de 300 quadros. Em uma rota define `PROBOOK_SURFACE_FRESH=1` para reimportar cada quadro. A outra usa o cache. Verifica os tempos de apresentação do vídeo e a quantidade de descritores. As medianas abrangem a criação dos processos e dos dispositivos e a apresentação sem janela. O tempo de CPU soma os dois processos. O teste não mede consumo elétrico nem fluidez de uma página.

### Diagnósticos opcionais na imagem de laboratório

Os comandos abaixo usam somente os vídeos da imagem. Eles não são executados automaticamente no HP. O primeiro exibe quatro quadros H.264 com uma pausa de demonstração. Os demais usam sequências de 60 quadros a 640 × 360. O programa não sincroniza a reprodução com áudio nem mede a taxa de atualização.

```sh
probook-video --present
/system/apps/Firefox/probook-surface vp9
/system/apps/Firefox/probook-surface h264
/system/apps/Firefox/probook-surface hevc
/system/apps/Firefox/probook-surface vp9 --shared
/system/apps/Firefox/probook-surface --ipc-check
/system/apps/Firefox/probook-surface vp9 --ipc
```

O código de saída 77 indica recurso indisponível. A indicação `readback=0` refere-se ao aplicativo. O caminho interno da apresentação no Mesa e a janela de uma página do Firefox precisam de medidas próprias.

## Planos independentes no FFmpeg privado

O shader pode escrever Y, U e V em três buffers distintos, com posições e passos de linha próprios. Quando o alocador entrega uma imagem única, os três descritores compartilham uma importação. Se alguma importação for recusada, o código libera as anteriores e usa um único buffer intermediário. A espera antes de tentar de novo é independente para cada tipo de alocação.

`python3 tools/firefox_codec.py` simula os dois alocadores e compara os pixels e tempos com a decodificação por software. Verifica também as margens das linhas e as mudanças de resolução em VP9. O modo sem diagnóstico confere a saída sem exigir marcadores. A simulação de três alocações não significa que o Gecko as use na página: o teste do Firefox continua exigindo a confirmação de memória compartilhada pelo próprio navegador.

## Conversão NV12 em 0.27.0

O par privado libavcodec e libavutil compartilha a função síncrona `av_probook_download`. A rotina [ProBookCPU.h](firefox/ProBookCPU.h) consome as linhas UV enquanto o buffer ainda está mapeado. A compilação carrega as bibliotecas privadas apenas para o laboratório. O FFmpeg do sistema permanece intacto.

Nos testes Linux, `PROBOOK_VIDEO_CPU_SPLIT=1` junto com `PROBOOK_VIDEO_STAGE=1` força a conversão pela CPU no próprio buffer de transferência. A rotina `tools/firefox_codec.py` exige o marcador `probook_unpack staged` em cada quadro dessa passagem e rejeita alocação UV adicional. Também testa o mapeamento direto, o shader com e sem buffer intermediário e a decisão adaptativa. Com `PROBOOK_VIDEO_TRACE=1`, cada conversão pelo shader registra se o par de vistas é novo ou reutilizado. Veja a [interpretação dos contadores](../docs/eficiencia.md#transferências-observadas).
