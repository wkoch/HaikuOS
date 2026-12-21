# Como o ProBook distribui o trabalho de vídeo

O controle de 0.24.0 roda na biblioteca FFmpeg privada do Firefox da imagem Radeon. As imagens beta 6 recebem o medidor do sistema. O driver ELAN atualizado acompanha a variante I²C e o laboratório. O código não muda o brilho, a taxa de atualização, o conteúdo dos sites ou a resolução de vídeo.

## Escolha por fluxo

1. Se o Gecko fornecer seu próprio dispositivo Vulkan, o navegador continua responsável pela textura e pela composição. Esse é o caminho ensaiado no Linux com DMA-BUF.
2. Na ausência de uma GPU compatível, a biblioteca segue com a decodificação por software. A seleção de Vulkan do laboratório continua restrita às GPUs AMD previstas pelo projeto.
3. Quando o Firefox precisa receber planos YUV em RAM depois de decodificar em Vulkan, a [biblioteca](../video/firefox/ProBookVideo.h) mede a conversão de NV12 para YUV420P por CPU e por shader. O vídeo continua sendo decodificado na GPU durante a comparação. Cada quadro passa por uma única conversão.
4. Um erro de transferência externa ou pelo menos 15 transferências acima de 16,667 ms em uma janela de 60 quadros suspendem novas tentativas de acelerar esse codec e tamanho por 30 segundos no mesmo processo. A proteção vale para novas aberturas com dimensões conhecidas. O fluxo em andamento conserva suas referências. Um erro fatal ainda pode interrompê-lo.

A [política](../video/firefox/ProBookAdaptive.h) inicia pela GPU. Desconsidera um aquecimento por rota, alterna nove amostras por rota e compara as medianas de tempo decorrido e de CPU da thread. O custo inclui obter a imagem do Firefox e transferir os pixels. O custo de outras threads, o consumo elétrico e o restante da composição ficam fora da decisão.

Para trocar, a alternativa precisa economizar pelo menos 15% e 20 µs de CPU, gastar menos de 8 ms e limitar o aumento de latência a 10% mais 50 µs. Se a rota atual levar pelo menos 8 ms, a política também aceita reduzir a latência em pelo menos 25% com custo de CPU até 25% mais 50 µs acima da atual. São escolhas experimentais. Nenhuma representa um limite térmico do HP.

O resultado vale pelos próximos 280 quadros. Depois dos primeiros 60 desse período, quatro atrasos consecutivos acima de 8 ms antecipam a nova comparação. Mudanças de resolução ou do espaçamento das linhas reiniciam a medição. Quando a conversão por shader está indisponível, a biblioteca usa a CPU e aguarda cerca de 300 quadros para tentar de novo. Os controles manuais para diagnóstico são `PROBOOK_VIDEO_SOFTWARE=1` para desabilitar a aceleração privada, `PROBOOK_VIDEO_CPU_SPLIT=1` para separar as cores na CPU e `PROBOOK_VIDEO_FIXED=1` para preservar a preferência anterior pelo shader.

## Medição no Haiku

O relatório do ProBook inclui uma janela de um segundo. Para medições mais longas, o [utilitário](../native/Efficiency.cpp) aceita de 1 a 3.600 segundos. Por exemplo, `probook-efficiency 120` observa dois minutos e encerra. Não há serviço permanente.

| Campo | Interpretação |
| --- | --- |
| `cpu_pct` | Tempo ativo agregado de todos os processadores dividido pelo tempo disponível. Inclui outros aplicativos. |
| `used_mib` | Páginas de memória usadas no fim da janela, em MiB. |
| `amd_peak_c` | Pico entre as amostras do sensor amd_thermal, quando publicado. |
| `battery_w`, `battery_j` | Potência média e energia estimada durante a descarga nos intervalos válidos. Incluem o sistema inteiro. |
| `battery_valid_s` | Duração coberta por pares de amostras válidas. Compare sempre com `elapsed_s`. |

A coleta usa o valor em mW ou multiplica mA pela tensão atual em mV conforme a unidade ACPI. Descarta intervalos com falhas, recarga ou taxa desconhecida, inclusive o -1 mA observado no HP. O marcador `na` indica dado indisponível. Uma amostra curta de bateria não prevê autonomia.

## Medição no Firefox

O [ensaio em Linux](../video/README.md#exportação-direta-no-firefox-em-linux) com `--metrics` grava somente contagens e medidas das páginas de teste locais. Há duas comparações independentes.

- No Firefox sem janela, compara software com a transferência adaptativa após decodificação Vulkan. Exige a mesma assinatura da amostra final. Os testes da biblioteca também comparam todos os quadros e tempos com a referência.
- No Firefox sob Weston, compara cópia na GPU e exportação direta. Exige que os identificadores das superfícies cheguem ao compositor e que os dois planos sejam usados pelo renderizador. Confere a amostra final dentro desse par.

O [coletor](../tools/efficiency.py) estima CPU da sessão Linux pela diferença dos contadores dos processos observados durante a reprodução. Processos breves podem escapar. A soma de RSS pode contar páginas compartilhadas mais de uma vez. Os sensores de potência, temperatura, ocupação do motor de vídeo, GPU e memória cobrem a placa inteira, incluindo outros programas. Ocupação de memória não indica bytes transferidos. Campos sem sensor ficam nulos.

Os percentis de intervalo em JavaScript medem as chamadas de `requestVideoFrameCallback`. O navegador pode agrupar ou omitir notificações. Para avaliar quedas use também `getVideoPlaybackQuality`. Nenhum desses tempos mede diretamente a resposta do painel ao toque. O laboratório Haiku verifica as mesmas notificações por clipe e repete o H.264 inicial depois de quatro mudanças de codec, reutilizando a textura WebGL.
