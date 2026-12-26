# Histórico de alterações

## 0.30.0 (2026-12-26)

- O FFmpeg privado do Firefox permite compartilhar a imagem NV12 com outro dispositivo lógico Vulkan. A opção fica desligada por padrão. O apresentador entre processos agora usa a seleção de GPU do decodificador do navegador.
- A conversão por CPU passa a espaçar tentativas de importar memória. O relatório distingue as tentativas evitadas e as superfícies reutilizadas.
- O driver ELAN seleciona o tratamento de toques conforme a versão do Haiku. O painel informa se não conseguiu persistir a escolha de energia. O comparador distingue agendador e registro do AMD P-States.
- O teste opcional de um minuto verifica VP9 Full HD no Haiku em QEMU e a exportação direta no Gecko do Linux.
- [Resultados e limitações por ambiente](docs/validacao.md#resultados-de-0300).

## 0.29.0 (2026-12-24)

Após o teste da 0.28.0 no ProBook: ponteiro do touchpad mais rápido, ABNT2 aplicado no início da sessão, modo sem turbo, AV1 desligado e autoplay do YouTube no Firefox, atalho Windows+M para o menu da Deskbar. `native/Atalho.cpp` virou `native/Sessao.cpp`. Quatro inicializações em QEMU aprovadas; sem teste no notebook.

Base: commit `6959ba9` (ProBook 0.18.0).

## Resumo do que foi feito

1. **Diagnóstico de capacidades Vulkan Video (`--caps`)**
   - Adicionado o modo `--caps` em `video/Decode.cpp` para verificar extensões de dispositivo e filas `VK_QUEUE_VIDEO_DECODE_BIT_KHR`, reportando `video_caps h264=… h265=… vp9=… av1=…` (ou `video_caps unavailable` com retorno `77`).
   - Extraído `SelectDevice()` em `video/Decode.cpp` para reutilização entre `ProbeCaps()` e `Open()`.
   - Integrado `--caps` ao relatório automático e à verificação do laboratório Radeon (`tools/lab-report.sh`, `tools/lab-check.sh` e `tools/radeon_lab.py`), com validação de consistência entre `video_device`, `video_caps` e `video_exit`.
   - `tools/check_video.py --native` passou a executar `--library`, `--caps` e `--decode`.

2. **Validação de H.265 (HEVC) via Vulkan Video no Linux**
   - Adicionado o parâmetro opcional `include_hevc=False` em `tools/video_samples.py` para manter inalterada a suíte do Firefox em QEMU e habilitar `hevc.mp4` (`libx265`) sob demanda.
   - `tools/check_video.py` passou a incluir `hevc.mp4` na comparação de hashes (300/300 quadros) e no benchmark CPU software vs Vulkan Video.
   - Atualizada a tabela de medições na Navi 48 (`1002:7550`) em `docs/graficos.md`:
     - H.264: 300/300 iguais — software 647 ms, Vulkan 45 ms
     - H.265: 300/300 iguais — software 1074 ms, Vulkan 52 ms
     - VP9: 300/300 iguais — software 649 ms, Vulkan 49 ms
     - AV1: 300/300 iguais — software 1001 ms, Vulkan 28 ms

3. **Suporte a `ELAN-touch` no comparador**
   - `tools/compare.py` (`input_status`) passou a exibir linhas `ELAN-touch` validadas (`slots` de 1 a 16 e `other_slot`).

4. **Testes**
   - `tests/test_video.py`: cobertura para casos válidos e inválidos de `video_caps`.
   - `tests/test_compare.py`: cobertura para linhas `ELAN-touch` válidas e inválidas.

## Arquivos criados e editados

- Criado: `HISTORICO.md`
- Editados:
  - `video/Decode.cpp`
  - `video/README.md`
  - `tools/lab-report.sh`
  - `tools/lab-check.sh`
  - `tools/radeon_lab.py`
  - `tools/check_video.py`
  - `tools/video_samples.py`
  - `tools/compare.py`
  - `tests/test_video.py`
  - `tests/test_compare.py`
  - `docs/graficos.md`

## Verificações executadas

- `python3 -m unittest discover -s tests -v`: 64/64 OK
- `python3 tools/check_video.py --native`: `video_library ok`, `video_device 7550`, `video_caps h264=1 h265=1 vp9=1 av1=1`, `video_decode h264 1920x1080 idr=1 p=3 nv12_crc=ok`
- `python3 tools/check_video.py`: 4/4 codecs (H.264, H.265, VP9, AV1) com 300/300 quadros iguais
- `python3 tools/check_firmware.py`: OK
- `python3 tools/check_controller.py --sanitize`: OK
- `tests/fullhd.cpp` com ASan/UBSan: OK
- `python3 tools/radeon_lab.py --check`: OK
- `python3 tools/probook.py check` e `python3 tools/browser.py check`: sem atualizações pendentes
- `native/DrmProbe.cpp` na Navi 48 local: `sdma_copy width=1920 height=1080 full=8294400 partial=2048 fences=2 pixels=ok`
- `bash -n` nos scripts shell e `git diff --check`: OK

## Limitações / não executado neste ambiente

- `probook-radeon-lab.img` não foi recompilada porque este ambiente não possui `meson`, `ninja`, `flex`, `bison`, `glslangValidator`, `pkg-config` nem os módulos Python `mako`, `yaml` e `packaging` exigidos por `tools/radv-build.sh`.
- Imagens beta 6 não foram recompiladas/verificadas em QEMU pois nenhum código dos pacotes beta 6 foi alterado.
- Testes físicos no HP ProBook x360 435 G7 permanecem pendentes.

# Ampliação de testes (2026-12-21)

- Novos: `tests/test_codec_env.py` (modos de transferência do Firefox, `verify_cpu_stage`, `desktop_state`, `tap`) e `tests/test_video_helpers.py` (`check_video.frames`, `composition_crc`, `vulkan_video.slices`, `webrender.verify`, `firefox_playback.verify_shared`).
- Suíte Python: 103 testes, todos OK. Headers nativos `Efficiency.h` e `ProBookAdaptive.h` com 100% das linhas.
- Não coberto aqui: orquestração de VM/QEMU, GPU real e o hardware do HP (touch, touchpad, microfone, Bluetooth e Renoir seguem sem confirmação física).

# Versão 0.28.0 (2026-12-24)

Após o primeiro teste no HP com a 0.27.0: clique na tela move o ponteiro antes de pressionar; touchpad em modo Precision Touchpad com rolagem e toque de dois dedos; leitura desligada por padrão em buscadores, YouTube e Hacker News. Pendentes: erro do YouTube após cerca de 1 min (causa desconhecida), microfone (`audio_test flat`) e Bluetooth. Depois, a imagem experimental ganhou o QuickLaunch com atalho em Windows+Espaço e Alt+Espaço.
