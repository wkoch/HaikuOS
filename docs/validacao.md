# Teste no HP ProBook x360 435 G7

Use o modelo e a configuração da [HP Brasil](https://www.hp.com/br-pt/shop/probook-x360-435-g7-18z98la.html) como referência. A placa de rede ou o SSD podem ter sido trocados. Um ID reconhecido indica enumeração do dispositivo. Teste a operação antes de concluir que está funcional.

## Antes de alterar o disco

1. Faça backup externo, teste a restauração e guarde as chaves de recuperação do sistema atual, se houver. Tenha mídia de reinstalação. Não apague o SSD durante os testes.
2. No Windows, execute `.\tools\inventory.ps1` no PowerShell. No Linux, use `bash tools/inventory.sh`. Para salvar, redirecione a saída para um arquivo local fora do Git. Os scripts não precisam de privilégios de administrador.
3. Confira o SHA-256 das imagens. Use um gravador de imagens em modo bruto para gravar **probook.img** em um pendrive vazio, de pelo menos 2 GB. A gravação substitui todo o conteúdo do pendrive. Confirme modelo e capacidade do destino. Não copie o arquivo para uma partição como um documento.
4. Inicie o pendrive pelo menu UEFI da HP. Escolha **Try Haiku**. Se necessário, conecte teclado e mouse USB. Escolha o mapa Brazilian (ABNT2) se corresponder ao teclado. Em caso de tela preta, pressione Espaço repetidamente no início do boot UEFI e experimente o modo gráfico de segurança do [carregador](https://i18n.haiku-os.org/userguide/data/export/docs/userguide/en/bootloader.html).
5. Abra **ProBook** no menu de aplicativos ou em `/boot/system/apps/ProBook`. Salve o relatório pelo botão ou pelo comando `probook-report`. Copie o arquivo da área de trabalho para outra mídia antes de desligar. Revise-o antes de compartilhar.
6. Se faltar toque ou touchpad, procure `PNP0C50` no relatório e compare com **probook-i2c.img** em outro pendrive. Use um de cada vez. Em caso de travamento ou regressão, volte ao primeiro. A versão 0.3.0 limita o módulo aos [IDs ELAN observados](hardware.md#experimento-com-hid-sobre-i²c).

Em cada imagem, teste o movimento e o clique do touchpad antes de tocar na tela. Depois, use o dedo para marcar os nove pontos no painel. Anote os resultados separadamente. No relatório da imagem experimental, procure as linhas `probook/elan ELAN071B` e `probook/elan ELAN2513`, além dos caminhos `/dev/input/.../i2c/...`. Na imagem básica é esperado que os marcadores do módulo experimental estejam ausentes.

## Validação da versão 0.18.0

A compilação com `python3 tools/probook.py images` testa [20 transferências DMA](graficos.md#dma-no-qemu) dentro da VM descartável. O host exige um único registro `edu dma table=32768 bytes=4096 partial=64 transfers=20 pixels=ok` em `out/build.log` antes de substituir a mídia anterior. Se o QEMU instalado não oferecer `dma_mask` em `qemu-system-x86_64 -device edu,help`, use uma instalação com suporte a EDU.

O comando `python3 -m unittest discover -s tests` inclui a identificação PCI, as cópias de pixels em memória e a validação dos pacotes do navegador. No QEMU, `verify` exige um pixel correto na leitura OpenGL nas duas imagens. A experimental deve identificar a placa virtual e confirmar que o framebuffer de boot cabe na região PCI correspondente. Na experimental, os dois boots também exigem a licença e a conferência dos dois firmwares da Radeon pelo driver. A linha `gpu_staging` registra as páginas da tabela de teste, os trechos físicos encontrados e o total de bytes preparados para a cópia completa e a atualização parcial. `submitted=0` confirma que o teste termina antes de enviar comandos à placa. A automação invoca `probook-gpu --full-hd` separadamente nos dois boots experimentais. Exige `gpu_layout source=virtual window_mib=16 relocated=0`, 4.052 páginas mapeadas e 8.296.448 bytes de cópia preparados. A linha `gpu_table contiguous=32768 identity_pages=4060 installed=0` confirma que o kernel reconstruiu a tabela em um único trecho físico e conferiu os endereços com a interface PCI do Haiku. A automação rejeita valores divergentes e registros ausentes ou duplicados. Também verifica que o driver EDU não aparece nas duas imagens finais. O [teste Full HD](graficos.md#dois-quadros-full-hd) roda sem intervenção no HP.

O teste NVMe experimental também inicia o Firefox, verifica a leitura automática e a abertura do original, compara uma textura de vídeo WebGL com o Canvas e mede a CPU da VM. As linhas `reader idle` e `motion` medem quatro segundos com o artigo parado em leitura e com 18 animações no original. A diferença em pontos percentuais aparece em `idle_delta_pp`. Veja [o método e os limites](graficos.md).

No Linux de desenvolvimento, use `python3 tools/probook.py prepare` e `python3 tools/check_controller.py` para simular a recepção do controlador com as fontes do Haiku. O mesmo comando testa [1.024 sequências de toque](hardware.md#alterações-da-versão-080) com o interpretador HID da base selecionada. Ambos os testes rodam na geração das imagens e no GitHub Actions. Para repetir a verificação de memória feita no GitHub, use `python3 tools/check_controller.py --sanitize` com os runtimes ASan e UBSan do GCC instalados.

Com as imagens prontas, rode `python3 tools/probook.py verify`. O teste automatizado inicia as duas imagens por USB e NVMe virtuais, verifica a variante do controlador, o teclado físico emulado e o virtual. No boot USB experimental, o QEMU também simula uma entrada HDA silenciosa e uma saída sem acesso ao áudio do computador. O teste abre o painel, clica nos nove alvos, repete dois cliques no mesmo alvo, salva quatro arquivos e verifica se o último mantém as etapas anteriores. A última etapa aciona **Gravar e ouvir (4 s)** com a entrada silenciosa e verifica se a reprodução foi dispensada. No teste NVMe experimental, o QEMU usa uma configuração ALSA privada com arquivos temporários. O teste injeta 730 Hz e exige pelo menos dez janelas de 100 ms da mesma frequência na saída, com tolerância de 20 Hz. O monitor espera até 90 segundos pela área de trabalho após a espera inicial. Os resultados ficam em `out/checks/`. O sufixo `-previous.txt` identifica o último resultado aprovado de uma rodada anterior e `-failed.txt` registra uma falha na rodada atual. Essas verificações podem ser repetidas sem o HP.

As verificações acima usam as duas mídias da beta 6. O [laboratório Radeon](graficos.md#laboratório-radeon) tem uma base própria, relatório automático e testes separados.

### Coleta única no notebook

Reserve uma coleta física para dúvidas sobre o comportamento real do hardware. Use a imagem experimental em *Try Haiku* com Brazilian (ABNT2). O painel captura os contadores ao abrir. **Reiniciar teste** registra os contadores antes de zerar a área e mantém até oito rodadas anteriores na mesma janela. Os totais do driver são cumulativos. O histórico do painel fica em memória até fechar a janela.

- Para a entrada, toque uma vez em cada alvo e use **Reiniciar teste**. Mova o ponteiro pelo touchpad e use os cliques habituais na área azul. Os botões do painel podem ser acionados pelo mouse USB.
- Para conferir a voz, feche o Gravador, selecione **Gravar e ouvir (4 s)** e fale. O trecho é reproduzido uma vez se houver sinal. O painel usa a entrada e a saída padrão e mantém o áudio apenas em memória. Para medir sem reproduzir, use **Testar microfone (4 s)**. **Testar saída** envia dois tons sem acessar a entrada.
- **Salvar relatório na Área de Trabalho** uma vez ao final basta. O relatório inclui o total de alvos verdes, botões e liberações a cada etapa. O painel conta eventos recebidos na área azul, inclusive do mouse USB. Não é preciso tirar fotos nem salvar uma coleta inicial.

Analise um arquivo com `python3 tools/interval.py arquivo`. A linha `panel` representa o estado atual e as linhas `snapshot` guardam a abertura e as rodadas encerradas. Se mais de oito rodadas forem encerradas, o primeiro intervalo acumula também as antigas. O relatório da versão 0.5.0 tinha só os contadores do driver. Não é possível recuperar dele o número exato de alvos verdes.

O comando `python3 tools/interval.py antes depois` compara os arquivos no Linux. Use arquivos do mesmo boot e na ordem indicada. O comparador rejeita versões diferentes e contadores que diminuíram, mas não detecta todo reinício. Em `ELAN-events`, `primary` e `secondary` contam acionamentos por caminho e `up` conta apenas as liberações do botão principal no driver. `slow20ms` conta leituras de pelo menos 20 ms por dispositivo. Consulte `max_us` diretamente no relatório para a leitura mais longa desde o início. O painel conta os eventos recebidos na área de teste, inclusive os do mouse USB.

A linha `ELAN-touch` da versão 0.8.0 indica em `slots` quantos conjuntos de campos o driver associou por pacote. O valor 1 inclui o modo de leitura simples. O contador `other_slot` indica quantos cliques começaram depois da primeira posição do quadro, inclusive em pacotes de continuação. O comparador conserva `slots` e calcula a diferença de `other_slot` por rodada. Esses campos permitem avaliar o uso da nova leitura sem guardar coordenadas.

O comando `probook-audio` consulta a entrada padrão. O argumento `--test` mede a entrada e `--listen` mede e reproduz um trecho com sinal. O argumento `--tone` testa apenas a saída. O campo `audio_test` do relatório do painel distingue ausência de dados (`no_buffers`), dados praticamente constantes (`flat`), sinal baixo (`low`) e variação maior (`signal`). O relatório registra em `audio_meter` a quantidade de blocos e a maior variação por canal dentro de um bloco, em milionésimos da escala digital. Abaixo de 1000 a classificação é `flat`, de 1000 a 9999 é `low` e de 10000 em diante é `signal`. Ruído também pode gerar variação. Em `audio_replay`, `skipped` indica que a reprodução foi dispensada, `sent` indica envio ao mixer e `failed` indica erro de reprodução. Nenhum desses campos contém áudio. Abrir outra janela do painel ou executar `probook-report` pelo Terminal não recupera o resultado da janela original.

Os campos `reads`, `errors`, `empty`, `invalid`, `packets` e `dropped` contam tentativas, erros de transporte, leituras sem dados, pacotes inválidos, pacotes válidos e descartes. São acumulados por dispositivo desde a inicialização do driver. Não some as linhas que repetem o mesmo produto. `delivered` indica quantas leituras de movimento foram entregues por aquele caminho. Uma entrega não garante deslocamento do ponteiro. O relatório só registra contagens, sem coordenadas nem teclas.

O relatório verifica se o processo `bluetooth_server` foi observado e lista os caminhos em `/dev/bluetooth/h2`. Isso não testa pareamento. O campo `keymap` compara o arquivo de mapa salvo com os originais do Haiku. Mapas personalizados ou ausentes aparecem como `other_or_default`.

## Teclado virtual

Na imagem experimental, abra **Teclado** e toque em um documento vazio no StyledEdit. Digite “Ação”, apague uma letra e corrija. Confira Shift, espaço, setas, Enter e os controles Mover e Fechar. Repita com a tela dobrada. Se o mouse funcionar e o dedo não, anote separadamente os resultados. O teclado de tela usa os eventos já entregues pelo Haiku.

O aplicativo e o complemento de entrada ficam no pacote `probook_teclado`. Para desfazer sua instalação em disco, retire o pacote de `system/packages` e reinicie. Caso a entrada pare de funcionar, inicialize pela imagem básica e mova o pacote do volume instalado para uma pasta de reserva. Nunca remova os pacotes originais do Haiku.

## Comparação com o Linux

No Linux do ProBook, execute na raiz do repositório, sem sudo. Desconecte periféricos desnecessários para reduzir diferenças entre as coletas.

```bash
mkdir -p reports
bash tools/inventory.sh > reports/linux.txt
```

Copie o relatório criado pelo aplicativo no Haiku para `reports/haiku.txt`. Depois de voltar ao Linux, rode o comparador local.

```bash
python3 tools/compare.py reports/linux.txt reports/haiku.txt
```

O inventário consulta sysfs e, quando disponível, o codec HDA em /proc. Registra também drivers usados no Linux, IDs de subsistema PCI e identificadores ACPI, HID e I²C. Não lê eventos do teclado nem solicita privilégios. Revise os dados antes de compartilhar. A pasta `reports/` fica fora do Git.

O comparador indica IDs presentes e ausentes. Ele não separa dispositivos idênticos. Um ID PCI também pode coincidir com um USB na saída do listdev. Uma ausência pode indicar falha de enumeração, dispositivo desativado ou diferença entre os relatórios. Se usar ambas as imagens, guarde os relatórios com nomes diferentes e compare cada um com o mesmo inventário.

Para medir o efeito da imagem experimental, mantenha os mesmos periféricos e use os dois relatórios na ordem abaixo.

```bash
python3 tools/compare.py reports/linux.txt reports/haiku.txt reports/haiku-i2c.txt
```

O sinal `+` indica um driver ou caminho que só aparece no segundo relatório. O sinal `-` identifica o que deixou de aparecer. Confira se a versão do Haiku e do painel é a mesma. O comparador recusa versões diferentes e relatórios em ordem invertida. Um novo caminho como `/dev/input/tablet/i2c/0` é motivo para repetir o teste de toque. O número final também pode mudar pela ordem de detecção.

## Critérios para uso diário

Anote para cada item a imagem, a revisão, o resultado, o que fez e qualquer falha. Registre novamente os itens que mudaram desde o último teste.

| Item | O que verificar |
| --- | --- |
| Inicialização e SSD | Três partidas a frio, reinício, desligamento, seis núcleos e memória. Confira o NVMe no DriveSetup sem inicializá-lo. Só teste escrita em volume descartável. |
| Vídeo | 1920 × 1080, brilho, vídeo contínuo, ausência de artefatos. Teste HDMI e USB-C DisplayPort com monitor. Resolução nativa não comprova aceleração 3D. |
| Teclado e touchpad | Ç, acentos, AltGr, Fn, iluminação, clique, arrasto, rolagem e uso simultâneo do teclado. Repita após reabrir a tampa. |
| Tela e modo tablet | Marque os nove pontos com o dedo, confira bordas, arrasto, gestos e caneta se houver. Verifique rotação e bloqueio do teclado ao dobrar. O painel não diferencia mouse de dedo. |
| Rede | Conecte a AX200 em 2,4 e 5 GHz, transfira um arquivo grande e teste reconexão. Verifique Bluetooth separadamente com mouse e fone. |
| Som e câmera | Teste alto-falantes, fone, microfone interno e externo, troca de saída, áudio HDMI, captura 720p e chamada. |
| Energia | Carga, estimativa e autonomia em bateria, ventoinha e temperatura. Teste tampa, suspensão e retorno sem trabalho aberto. |
| Portas e periféricos | Verifique ambas as USB-A, dados e carga USB-C com fonte adequada, microSD, leitor de digitais e acessórios usados. |
| Software | Navegador, sites de trabalho, chamadas, documentos, impressão e restauração de backup. |

## Instalação como sistema único

Somente depois de aceitar as limitações medidas. Se houver falha de armazenamento, travamento ou aquecimento anormal, interrompa os testes. Mantenha o pendrive de recuperação e prefira instalar primeiro num SSD reserva.

Para um disco dedicado em UEFI, confirme o destino no DriveSetup. Use GPT, uma partição de sistema EFI em FAT32 e outra Be File System para o Haiku. **Reparticionar e formatar apaga dados.** No [Installer](https://i18n.haiku-os.org/userguide/data/export/docs/userguide/en/applications/installer.html), selecione o volume BFS como destino e use *Tools → Install EFI loader* na partição EFI do mesmo disco. Confirme o boot sem o pendrive e repita a matriz. Para retirar o driver, inicie pela imagem básica, monte o volume instalado e mova apenas `probook_i2c-*.hpkg` de `system/packages` desse volume para uma pasta de reserva, com o sistema instalado desligado.

## Resultados de 0.18.0

As duas imagens da beta 6 iniciaram por USB e NVMe virtuais. No teste NVMe da imagem com I²C, o Firefox registrou 60,1 chamadas de animação por segundo. Os vídeos de cinco segundos em H.264, VP9 e AV1 tiveram 300 quadros cada e nenhuma perda registrada. A CPU da VM marcou 26,8%, 28,1% e 28,6%, respectivamente. O caminho de gravação e escuta reproduziu o tom injetado de 730 Hz em 39 janelas de 100 ms.

A [validação de vídeo](graficos.md#vulkan-video-na-versão-0180) separa a inicialização da imagem de laboratório do ensaio em GPU física no Linux. A execução virtual não usou uma Radeon do host.

## Resultados de 0.19.0

As imagens da beta 6 passaram nas quatro inicializações virtuais USB e NVMe. No Firefox da imagem I²C, a animação registrou 60,2 chamadas por segundo e os clipes de H.264, VP9 e AV1 registraram 300 quadros cada, sem descartes nesta execução. O teste de áudio reconheceu o sinal sintético de 730 Hz em 39 janelas de 100 ms. A entrada física do microfone segue sem confirmação.

A [imagem Radeon](graficos.md#firefox-e-vulkan-video-na-versão-0190) tem um teste independente e sem rede. A página incorpora três clipes no HTML para permitir a leitura de pixels pelo Canvas. A aprovação exige o fim dos três vídeos, pixels claros e escuros em cada um, o marcador WebGL na tela da VM e o registro do FFmpeg privado para H.264 e H.265. A ausência de GPU AMD na VM deve produzir o código 77 para a consulta de capacidades e a decodificação Vulkan.

## Resultados de 0.20.0

| Ambiente | Evidência |
|---|---|
| Linux, Firefox 162 em cópia temporária, Radeon Navi 48 | H.264, HEVC e VP9 em 1080p60. Cada clipe registrou 300 quadros Vulkan, 300 imagens compartilhadas, uma alocação UV e zero descartes na execução final. |
| Linux, FFmpeg privado | Os pixels e os tempos de 900 quadros coincidiram com a CPU, inclusive com uma imagem única e linhas de largura maior que a área visível. O VP9 passou também na troca de resolução, com 90 quadros. |
| Haiku hrev60317 no QEMU, Firefox 161, sem Radeon | Os cinco vídeos terminaram com leitura dos pixels e confirmação visual do marcador WebGL. O log indicou `Firefox private FFmpeg software h264=60 hevc=60 vp9=60`. VP8 e AV1 foram testados para verificar a reprodução após a troca da biblioteca. |
| Beta 6 no QEMU | As duas imagens iniciaram por USB e NVMe. O Firefox registrou 60,1 chamadas de animação por segundo. Em 300 quadros por vídeo, houve seis descartes em H.264 e zero em VP9 e AV1. O teste de áudio reconheceu o sinal sintético em 38 janelas. |

Os clipes de 1080p60 duram cinco segundos cada. O resultado em uma execução não garante reprodução contínua sem perdas. O teste de vídeo no Haiku virtual não mede a aceleração na Renoir. O teste de áudio usa um sinal gerado pelo host e não confirma a captura da voz no HP.

## Resultados de 0.21.0

| Ambiente | Evidência e limites |
| --- | --- |
| Radeon Navi 48 em Linux, composição fora da tela | O teste H.264 conferiu os quatro quadros NV12 e a composição RGBA de vídeo com controles. Para validar o RGBA, a CPU leu 4.320 bytes por quadro. O teste não apresenta a imagem no painel. |
| Firefox 162 em uma cópia temporária no Linux | H.264, HEVC e VP9 entregaram 300 quadros Vulkan por clipe em 1080p60. Os 900 quadros passaram pelo intermediário e o Gecko confirmou as 900 imagens compartilhadas. A execução final não teve descartes. Em uma rodada anterior houve 17 descartes em VP9. Os clipes duram cinco segundos. |
| FFmpeg privado na Navi 48 | Os pixels e tempos dos três codecs coincidiram com a decodificação por software. Os caminhos de escrita direta e intermediária passaram na validação Vulkan. A troca de resolução em VP9 incluiu 854 × 480 e a retomada da conversão pela GPU. Após a correção, 24 sequências de 150 quadros produziram o mesmo resultado sem o erro de referência Vulkan. |
| Haiku hrev60317, QEMU sem Radeon | O laboratório inicializou e o Firefox 161 reproduziu os cinco clipes. O log confirmou 60 quadros por software para H.264, HEVC e VP9. A consulta de capacidades, a decodificação Vulkan e a composição retornaram 77, como esperado em uma VM sem GPU AMD. |
| Haiku beta 6 em QEMU | As duas imagens iniciaram por USB e NVMe emulados. O Firefox registrou 60,1 chamadas de animação por segundo e a gravação detectou o tom sintético em 39 janelas. |
| Simulador I²C | No cenário de 64 interrupções perdidas, a espera passou de 17,75 para 8,45 ms. A parada do controlador durante a leitura respeitou o limite de 56 ms. |

### Tempo de CPU no ensaio isolado de VP9

A última execução de `python3 tools/firefox_codec.py --firefox /usr/bin/firefox --ffvpx --measure-transfer` mediu a mediana de cinco passagens por 300 quadros no processo de teste, com uma imagem reutilizada. A decodificação foi pela GPU em todas as passagens.

| Memória do destino | Separação por CPU | Separação por GPU |
| --- | ---: | ---: |
| Privada, com escrita direta | 81 ms | 54 ms |
| Compartilhada, com cópia intermediária | 133 ms | 127 ms |

Na memória compartilhada, outra rodada marcou 135 ms e 136 ms. Essa variação impede concluir que houve economia de CPU no caminho usado pelo Firefox. O ensaio exclui a renderização da página, o áudio e a apresentação. Também não mede temperatura ou bateria no ProBook.

## Resultados de 0.22.0

| Ambiente | O que o teste demonstrou |
| --- | --- |
| Radeon Navi 48 em Linux, apresentador independente | A fila Vulkan sem janela recebeu 300 superfícies de cada formato em 1080p60 (H.264, HEVC e VP9), mais 180 de VP9 adaptativo. Os tempos e as dimensões coincidiram com a referência. A aplicação não leu os pixels de volta. A fila não comprova o conteúdo visível no painel do HP. |
| Firefox em Linux na mesma Radeon | O navegador decodificou 900 quadros, sem descartes nesta execução. Os 900 passaram pelo intermediário e houve cinco tentativas de importação recusadas em cada vídeo. A decodificação usou Vulkan e o shader separou os planos de cor. |
| VP9 adaptativo na biblioteca | As seis etapas de 30 quadros passaram por 640 × 360, 1280 × 720, 640 × 360, 854 × 480, 426 × 240 e 640 × 360. Os pixels e tempos coincidiram nos caminhos direto e intermediário. As sentinelas no preenchimento das linhas permaneceram intactas. |
| Método de atualização do Firefox para Haiku, isolado | Após o primeiro preenchimento de uma janela Full HD, dois retângulos de 16 × 16 em cantos opostos exigiram 2.048 bytes de cópia e uma sincronização. A caixa envolvente anterior media 8.294.400 bytes. O teste usa substitutos da API gráfica. O patch ainda precisa de uma compilação completa do Firefox. |
| Haiku beta 6 no QEMU | As duas imagens iniciaram por USB e NVMe. O áudio de teste de 730 Hz passou em 38 janelas de 100 ms. A captura da voz pelo microfone físico permanece pendente. |
| Haiku hrev60317 no QEMU | A janela de 960 × 540 abriu e o teste reconheceu a ausência da Radeon. O Firefox 161 reproduziu H.264, HEVC, VP9, VP8 e AV1. Cada último quadro virou uma textura WebGL, com conferência dos pixels antes e depois da sobreposição. A VM valida a composição por software. |
| Simulador de entrada | As 1.024 sequências de nove toques passaram, além das quatro combinações de troca de dedo no fim de um arrasto. |

Os [comandos reproduzíveis](../video/README.md#superfícies-do-ffmpeg) separam a apresentação, a transferência e o navegador. Não houve medição de bateria, temperatura ou uso diário no ProBook nesta versão.

## Resultados de 0.23.0

**Firefox 162 em Linux com Radeon Navi 48.** Em uma rodada de cinco segundos por clipe a 1080p60, os dois modos importaram todos os descritores no compositor. A página conferiu a mesma assinatura da amostra final em cada par. Os números de descartes são de uma execução e variam conforme o agendamento. Não representam a taxa de atualização do painel.

| Formato | Importações diretas | Pares de texturas observados na rota direta | Descartes com cópia na GPU | Descartes com exportação direta |
| --- | ---: | ---: | ---: | ---: |
| H.264 | 300 | 293 | 11 | 6 |
| HEVC | 300 | 298 | 3 | 1 |
| VP9 | 300 | 299 | 8 | 0 |

A rota de compatibilidade, executada separadamente sem o compositor Wayland, usou o intermediário de memória compartilhada nos 900 quadros. Em outro ensaio, o Gecko importou diretamente 180 quadros VP9 em seis trechos consecutivos no mesmo vídeo. A página observou 640 × 360, 1280 × 720, 640 × 360, 854 × 480, 426 × 240 e 640 × 360 nessa ordem.

**Apresentador independente.** Na mesma Radeon, dois dispositivos Vulkan compartilharam as superfícies de 900 quadros Full HD e 180 quadros com trocas de resolução. Em uma execução separada com leitura explícita, as assinaturas dos pixels visíveis após a importação e os tempos coincidiram com a decodificação por software. A verificação foi repetida com a camada de validação Vulkan e a verificação de sincronização.

**Janela do Firefox 161.** A classe de desenho do porte com o patch processou 300 quadros Full HD sem cópia entre bitmaps no teste instrumentado em Linux. Na VM do Haiku, o mesmo código atualizou 64 quadros de 320 × 180 em uma BView fora da tela. O teste leu os pixels dos cantos e do centro e conferiu o redesenho adiado. A VM usa BBitmap, BView e app_server reais. Os objetos do Gecko e a trava da janela são simulados. Ainda falta compilar o navegador inteiro com essa mudança.

**Imagens do Haiku.** As duas imagens beta 6 iniciaram por USB e NVMe em QEMU. O áudio sintético passou em 39 janelas. O simulador HID passou nas 1.024 sequências de nove toques e na [disputa por relatórios](hardware.md#espera-do-elan-em-0230). Na imagem hrev60317, o apresentador sinalizou a ausência da GPU nos seis casos de um e dois dispositivos. O Firefox reproduziu os cinco formatos por software e concluiu a verificação WebGL. A bateria, a temperatura e a fluidez na Renoir permanecem sem medição.

## Resultados de 0.24.0

**Firefox 162 em Linux, Radeon Navi 48.** Na [rodada completa](firefox-0.24.0.json), o navegador sem janela reproduziu clipes de cinco segundos a 1080p60 em dois perfis descartáveis por codec. Os seis testes não tiveram descartes. A assinatura da amostra final coincidiu em cada par. A tabela divide o tempo de CPU aproximado da sessão pela duração efetivamente observada, entre 4,754 e 5,066 segundos. Uma CPU lógica ocupada por um segundo corresponde a 1.000 ms/s.

| Codec | CPU por software (ms/s) | CPU adaptativo (ms/s) | Placa por software (W) | Placa adaptativo (W) | p99 da transferência adaptativa (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| H.264 | 789 | 699 | 25,88 | 26,24 | 2,440 |
| HEVC | 936 | 742 | 25,50 | 27,18 | 2,435 |
| VP9 | 805 | 684 | 25,53 | 26,47 | 4,296 |

A [política](eficiencia.md) escolheu o shader em cada clipe. Em cada sequência de 300 quadros, a CPU separou as cores em dez amostras e a GPU nas 290 restantes. No teste isolado da biblioteca, os pixels e os tempos coincidiram com a referência nos 900 quadros Full HD e nos 180 quadros VP9 com mudanças de tamanho. A seleção foi refeita a cada transição.

A potência da placa aumentou enquanto o tempo de CPU diminuiu. O sensor inclui todas as tarefas da placa e exclui o consumo do restante do computador. A amostra é curta, a ordem foi fixa e houve outras tarefas simultâneas. Ainda não há conclusão sobre autonomia, temperatura ou economia total na Renoir.

**Gecko e WebRender sob Weston.** O compositor importou os 1.080 descritores de cada rota. A exportação direta teve 23 descartes contra 19 com a cópia na GPU. A primeira rodada teve 17 contra 10. As assinaturas finais coincidiram dentro de cada par. A exportação direta segue restrita ao perfil de teste. Os números não são comparáveis aos do navegador sem janela.

**Haiku em QEMU.** As variantes beta 6 completaram os quatro boots por USB e NVMe. A captura do tom de 730 Hz passou em 39 janelas. O relatório coletou CPU e memória e reconheceu a ausência dos sensores. No laboratório hrev60317, o Firefox 161 utilizou software, com H.264, HEVC, VP9, VP8, AV1 e H.264 novamente. Uma única textura WebGL recebeu o quadro final de cada clipe. Os pixels da primeira e última amostras coincidiram. A página registrou quatro descartes no primeiro clipe e zero nos outros cinco. A janela de oito segundos durante a reprodução mediu 16,09% de CPU da VM. A medição não inclui uma Radeon física.

## Resultados de 0.25.0

**Vídeo entre processos.** Na Radeon Navi 48 do Linux, o apresentador independente importou e apresentou 300 quadros Full HD de cada codec (H.264, HEVC, VP9) e 180 de VP9 com seis segmentos de resolução variável. Os 1.080 quadros conferiram com a referência por software em outra passagem, incluindo as assinaturas dos pixels, os tamanhos e os tempos. A camada de validação Vulkan não apontou erros. O teste de apresentação dispensa o download de pixels pelo aplicativo e mantém um quadro em trânsito. Esse consumidor ainda roda fora do Firefox.

**Janela do Gecko.** A classe de desenho do Firefox 161 com o patch local passou nos 300 quadros Full HD instrumentados e nos 64 quadros com o app_server em QEMU. No caso de exposição parcial, a região visível ganhou os pixels novos e o centro da janela permaneceu intacto. Não houve cópia entre bitmaps nos quadros de tamanho constante. O teste inclui os recortes nas bordas e a recuperação após falhas de alocação. O navegador distribuído mantém o libxul original.

**Firefox 162 em Linux.** O [relatório da rodada final](firefox-0.25.0.json) separa os descartes até a primeira notificação a partir de um segundo de vídeo dos ocorridos depois dela. Cada clipe com WebRender passou duas vezes em cada rota, com inversão da ordem. Os clipes sem janela passaram uma vez em cada rota. As assinaturas finais coincidiram em cada comparação.

| Ensaio | CPU da sessão (ms/s) | Placa (W) | Descartes iniciais | Descartes posteriores | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sem janela, software | 830,8 | 24,98 | 4/181 | 10/719 | 14/900 |
| Sem janela, adaptativo | 710,8 | 26,74 | 0/181 | 0/719 | 0/900 |
| WebRender, cópia na GPU | 553,9 | 27,79 | 16/420 | 3/1.740 | 19/2.160 |
| WebRender, exportação direta | 557,9 | 27,74 | 32/420 | 4/1.740 | 36/2.160 |

O tempo de CPU estimado caiu 14,4% no par sem janela e a potência média da placa subiu 1,76 W. O método não mede o gasto elétrico do sistema inteiro. No WebRender, 16 dos 17 descartes adicionais da exportação direta ocorreram no início. Na rodada preliminar foram 35 descartes contra 32 no total. A vantagem da cópia variou entre rodadas. Mantivemos a exportação direta no perfil de testes. A carga de outras tarefas no computador pode afetar o tempo de apresentação e os sensores da placa. Veja [como reproduzir e interpretar](eficiencia.md).

**Haiku em QEMU.** As duas variantes beta 6 iniciaram por USB e NVMe. A captura de áudio sintético passou em 39 janelas. No laboratório hrev60317, o teste entre processos transferiu 128 descritores em 64 mensagens, incluindo 32 fragmentadas. Os nove ensaios de apresentação sem Radeon retornaram indisponibilidade. O Firefox 161 reproduziu H.264, HEVC, VP9, VP8, AV1 e novamente H.264 por software. Em uma repetição, o registro do HEVC identificou 59 de 60 quadros apesar dos 60 contados pela página. A coleta passou a conferir os marcadores dos três codecs no fim da execução, inclusive quando há outras mensagens na mesma linha. A exigência de 60 quadros por clipe foi mantida. A nova execução registrou 120 quadros H.264, 60 HEVC e 60 VP9. A página informou quatro descartes no primeiro H.264 e nenhum nos cinco clipes seguintes. A origem da divergência anterior permanece incerta.

## Resultados de 0.26.0

**Apresentador Vulkan em dois processos, Linux e Radeon Navi 48.** As assinaturas dos pixels e os tempos de apresentação dos 1.080 quadros conferiram com a referência em software. O teste com a camada de validação Vulkan repetiu os clipes, incluindo as trocas de resolução. A conferência dos pixels ocorreu em uma execução separada da apresentação.

| Vídeo | Quadros | Importações novas | Reutilizações | Descritores enviados |
| --- | ---: | ---: | ---: | ---: |
| H.264 Full HD | 300 | 6 | 294 | 12 |
| HEVC Full HD | 300 | 7 | 293 | 14 |
| VP9 Full HD | 300 | 5 | 295 | 10 |
| VP9 em seis segmentos | 180 | 24 | 156 | 48 |
| Total | 1.080 | 42 | 1.038 | 84 |

Nos [seis pares de medições](ipc-0.26.0.json) com VP9 Full HD, a mediana de CPU dos dois processos caiu de 85,9 para 78,7 ms por 300 quadros. A mediana de tempo decorrido caiu de 594,0 para 579,2 ms. Uma segunda rodada de seis pares com compilação limpa confirmou a direção do ganho. A CPU caiu de 83,9 para 77,2 ms e o tempo decorrido caiu de 593,8 para 581,9 ms. O [teste](../video/README.md#exportação-direta-no-firefox-em-linux) apresenta os quadros sem o relógio de reprodução do navegador. Os 84 descritores, antes 2.160, medem trabalho de comunicação. Essa contagem não mede bytes de vídeo transportados pela RAM.

**Gecko e WebRender.** No teste dos métodos de renderização do Firefox 161, uma falha de acesso direto no primeiro quadro levou a 300 cópias em 300 quadros no controle e uma cópia com o [patch do SWGL](graficos.md#recuperação-do-webrender-em-0260). O resultado do patch se repetiu no Haiku em QEMU. A janela, o alvo de desenho e a rasterização são simulados nesse teste. O teste separado da janela com o app_server passou nos 64 quadros. Nenhum desses dois ensaios executa um libxul recompilado.

**Firefox 162 em Linux.** Na [rodada desta versão](firefox-0.26.0.json), o navegador sem janela consumiu 840,7 ms de CPU por segundo em software e 705,7 ms/s com a rota adaptativa. Ambas completaram 900 quadros sem descartes. A potência média da placa foi de 26,27 e 26,51 W, respectivamente. No WebRender com janela, a exportação direta descartou 21 de 2.160 quadros e a cópia descartou 41. O resultado relativo se inverteu desde a 0.25.0. O navegador em Linux usa sua própria implementação de DMA-BUF, independente do cache do apresentador. Mantivemos o teste em perfil temporário. As cargas simultâneas e os sensores da placa inteira limitam a comparação.

**Entrada e áudio.** O simulador passou nas 512 entregas de relatórios entre consumidores, nos 128 casos de aborto ou leitura tardia e nas 1.024 sequências de nove toques. As duas variantes beta 6 iniciaram por USB e NVMe em QEMU. A gravação sintética passou em 39 janelas. Os testes não confirmam o comportamento do touchpad, da tela e do microfone no HP.

**Laboratório do Haiku em QEMU.** No hrev60317, o transporte local completou 128 mensagens. Metade levou descritores e outra metade reutilizou as referências simuladas. O aplicativo detectou corretamente a ausência de GPU física. O Firefox 161 usou software para os seis clipes, com cinco descartes no primeiro H.264 e zero nos cinco clipes seguintes. O teste gráfico também confirmou a leitura dos pixels finais pela página.

## Resultados de 0.27.0

**Firefox 162 no Linux com a Radeon Navi 48.** Nos [dados desta rodada](firefox-0.27.0.json), a sessão sem janela consumiu em média 855,4 ms de CPU por segundo em software e 781,5 ms/s com a transferência adaptativa. A potência média da placa subiu de 24,23 W para 26,11 W. A medição inclui outras cargas, entre elas compilações e máquinas virtuais. São clipes de cinco segundos e uma passagem por formato e rota. Este ensaio não mede autonomia ou temperatura do ProBook.

| Vídeo 1080p60 | CPU em software (ms/s) | CPU adaptativa (ms/s) | Descartes em software | Descartes com adaptação |
| --- | ---: | ---: | ---: | ---: |
| H.264 | 800,7 | 808,9 | 0 | 0 |
| HEVC | 923,1 | 806,7 | 1 | 0 |
| VP9 | 842,0 | 728,7 | 0 | 0 |

A rota adaptativa criou 16 pares de vistas Vulkan e reutilizou pares existentes 854 vezes. Os 870 quadros convertidos pelo shader usaram um buffer intermediário. Os outros 30 tiveram conversão na CPU nesse buffer, eliminando uma cópia de 31.104.000 bytes no conjunto. Esse valor conta os bytes visíveis de UV que o algoritmo anterior copiaria nessas mesmas condições. A entrega dos planos em RAM continua necessária. Com janela e WebRender, a exportação direta descartou 24 de 2.160 quadros e a cópia descartou 21. Após o trecho inicial de cada vídeo, os valores foram 2 e 8 em 1.740 quadros, respectivamente.

**Testes isolados.** Em Linux, a comparação com software confirmou os pixels e tempos de 300 quadros por formato e de 180 quadros VP9 com mudanças de resolução. A execução incluiu a camada de validação Vulkan, mapeamento direto e transferência intermediária forçada. As sentinelas da conversão UV também cobrem larguras ímpares e linhas de tamanhos diferentes.

**Haiku em QEMU.** As duas imagens beta 6 iniciaram por USB e NVMe. A entrada sintética de 730 Hz foi reconhecida em 38 janelas. No laboratório hrev60317, o Firefox 161 reproduziu seis clipes de 60 quadros em software, com cinco descartes no primeiro e nenhum nos demais. O Gecko registrou 300 imagens em memória compartilhada no conjunto. As nove tentativas de apresentação Vulkan indicaram ausência de dispositivo. No teste separado do compositor, o app_server preservou os pixels anteriores durante o cancelamento até a repintura. O libxul do navegador segue original.

## Resultados de 0.30.0

**Firefox 162 no Linux, Radeon Navi 48.** A [medição local](firefox-0.30.0.json) reúne três clipes Full HD a 60 quadros por segundo, com 300 quadros por codec. As três rotas sem janela entregaram os 900 quadros sem descartes. A CPU representa a sessão do navegador e pode somar o tempo de várias threads.

| Rota sem janela | CPU em ms por segundo | Descartes |
| --- | ---: | ---: |
| Software | 859,0 | 0/900 |
| Vulkan com conversão adaptativa | 699,8 | 0/900 |
| Vulkan com segundo dispositivo lógico | 742,0 | 0/900 |

A rota adaptativa evitou 579 tentativas de importação. Ainda houve passagem por memória intermediária em todos os 900 quadros. A rota opcional importou 16 superfícies e reutilizou as vistas 884 vezes. A potência no JSON é da placa inteira. Havia outras tarefas em execução no computador. Uma rodada curta não estabelece economia de energia nem permite prever a autonomia do ProBook.

**WebRender em Wayland.** Em outra série, o Gecko com DMA-BUF registrou 41 descartes em 2.160 quadros com cópia e 36 em 2.160 com exportação direta. Após o primeiro segundo de cada vídeo houve 10 e 13 descartes, respectivamente. A CPU ficou em 589,5 e 591,7 ms/s. Os resultados não demonstram vantagem consistente em fluidez.

**VP9 contínuo no Linux.** Em [duas passagens de um minuto](vp9-minuto-0.30.0.json), o Gecko importou as 3.600 superfícies Full HD em cada rota. Na exportação direta houve três descartes no início e zero nos 3.540 quadros seguintes. Com cópia houve quatro no início e um depois. As assinaturas dos pixels finais coincidiram. A CPU da sessão foi de 206,7 ms/s na exportação direta e 200,6 ms/s com cópia. A medição ocorreu sob carga variável. O arquivo local reúne doze repetições do mesmo trecho sem trocar de fonte. Esse teste não reproduz streaming adaptativo, rede ou scripts do YouTube.

**Vulkan e recuperação.** Com validação de sincronização, o apresentador independente conferiu pixels e tempos de H.264, HEVC e VP9, inclusive entre processos. Outros 180 quadros de VP9 passaram por seis trechos com mudanças de resolução. Ao recusar a primeira importação em teste isolado, o FFmpeg voltou à rota local uma única vez. Os 300 quadros VP9 e seus tempos corresponderam à referência.

Uma passagem adicional pelo executável `tests/firefox_video.c` limitou o processo a 128 descritores abertos. Tanto a rota adaptativa como a rota com segundo dispositivo coincidiram com a referência por software nos 3.600 quadros do VP9 de um minuto, incluindo os tempos. Com o segundo dispositivo houve cinco importações e 3.595 reutilizações. O alocador desse teste é sintético. A passagem no Firefox real registrou transferências intermediárias.

**Haiku em QEMU.** As duas imagens beta 6 iniciaram por USB e NVMe. Uma execução do teste AV1 atingiu o limite de 12 segundos. A repetição com as mesmas imagens e o mesmo limite passou, sem causa estabelecida. O perfil temporário de teste habilita AV1 explicitamente. A simulação do touchpad passou nas duas revisões do complemento do Haiku, com verificação de memória e comportamento indefinido.

No ensaio contínuo da beta 6 em QEMU, o Firefox 161 registrou uma notificação de apresentação em 42.000 ms e terminou o VP9 em 60.000 ms de mídia, com um descarte em 3.600 quadros. A reprodução levou 60.118 ms e a CPU média da VM ficou em 26,1%. Os controles H.264 e AV1 de cinco segundos terminaram com zero descartes. Esse resultado mede a reprodução local por software. A falha relatada no YouTube continua sem causa determinada.

Na hrev60317, o Firefox 161 reproduziu seis clipes por software. Houve quatro descartes no primeiro clipe e nenhum nos outros cinco. A verificação registrou 300 entregas em memória compartilhada. Sem a GPU, os nove testes de apresentação Vulkan retornaram indisponibilidade e o protocolo entre processos passou em 128 mensagens simuladas. O teste isolado do `app_server` conferiu 64 quadros e a recuperação após cancelamento. Nenhuma dessas verificações comprova aceleração na Renoir.

## Quando migrar para o SSD

**A versão 0.30.0 permanece experimental.** Houve testes físicos em versões anteriores. O Wi-Fi, a saída de som, o teclado ABNT2, o mouse USB e o framebuffer Full HD a 60 Hz funcionaram no HP. Os resultados no Linux com outra Radeon e os boots em QEMU não substituem a confirmação na Renoir.

Antes de considerar a troca do sistema único, acompanhe estas etapas em ordem.

1. **Integrar o vídeo à apresentação.** O compositor do Firefox precisa consumir a superfície do decodificador sem a cópia intermediária e entregar o resultado à tela. Validar retomada após troca de resolução e caminho por software em caso de indisponibilidade.
2. **Consolidar o suporte físico em uma imagem.** Verificar o boot com a Renoir, os cliques e movimentos do touchpad, os toques, a voz no microfone, o Bluetooth, o brilho e a recuperação após suspensão. A beta 6 e o laboratório usam kernels diferentes. Um resultado em uma dessas imagens não aprova a outra.
3. **Confirmar uso diário e recuperação.** Comparar com Linux no mesmo HP, com os mesmos sites, clipes, brilho e duração. Observar fluidez sustentada, temperatura, bateria, reconexão da rede, reinicializações, NVMe e recuperação de backup. Acompanhar também rotação, câmera, leitor de cartões e biometria para a meta de suporte completo.

Para minimizar testes físicos, o painel mantém o histórico das rodadas em uma sessão e o laboratório produz seu relatório Radeon automaticamente. Não é preciso repetir a coleta inicial do Linux a cada versão.
