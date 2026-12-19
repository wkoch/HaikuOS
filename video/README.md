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
