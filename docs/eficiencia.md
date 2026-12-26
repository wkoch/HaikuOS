# Como o ProBook distribui o trabalho de vídeo

O controle de 0.30.0 roda na biblioteca FFmpeg privada do Firefox da imagem Radeon. As imagens beta 6 recebem o medidor do sistema. O driver ELAN atualizado acompanha a variante I²C e o laboratório. O código não muda o brilho, a taxa de atualização, o conteúdo dos sites ou a resolução de vídeo.

## Escolha por fluxo

1. Se o Gecko fornecer seu próprio dispositivo Vulkan, o navegador continua responsável pela textura e pela composição. Esse é o caminho ensaiado no Linux com DMA-BUF.
2. Na ausência de uma GPU compatível, a biblioteca segue com a decodificação por software. A seleção de Vulkan do laboratório continua restrita às GPUs AMD previstas pelo projeto.
3. Quando o Firefox precisa receber planos YUV em RAM depois de decodificar em Vulkan, a [biblioteca](../video/firefox/ProBookVideo.h) mede a conversão de NV12 para YUV420P por CPU e por shader. O vídeo continua sendo decodificado na GPU durante a comparação. Cada quadro passa por uma única conversão.
4. Um erro de transferência externa ou pelo menos 15 transferências acima de 16,667 ms em uma janela de 60 quadros suspendem novas tentativas de acelerar esse codec e tamanho por 30 segundos no mesmo processo. A proteção vale para novas aberturas com dimensões conhecidas. O fluxo em andamento conserva suas referências. Um erro fatal ainda pode interrompê-lo.

A [política](../video/firefox/ProBookAdaptive.h) inicia pela GPU. Desconsidera um aquecimento por rota, alterna nove amostras por rota e compara as medianas de tempo decorrido e de CPU da thread. O custo inclui obter a imagem do Firefox e transferir os pixels. O custo de outras threads, o consumo elétrico e o restante da composição ficam fora da decisão.

A política considera a mediana e a segunda maior latência das nove amostras por rota. Assim tolera uma pausa isolada. Para trocar por economia de CPU, exige uma redução de pelo menos 15% e 20 µs, limita o aumento da mediana de latência a 10% mais 50 µs e exige que a segunda maior latência fique abaixo de 8 ms.

Quando há atrasos, a alternativa pode gastar até 25% mais 50 µs de CPU se melhorar a segunda maior latência e atender a um dos critérios abaixo.

- Reduzir em pelo menos 25% a mediana de latência quando ela atinge 8 ms.
- Reduzir em pelo menos 25% a segunda maior latência, levando-a de 8 ms ou mais para menos de 8 ms e preservando o limite de aumento da mediana.

Esses valores são experimentais. O controle não altera a taxa de atualização.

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


Com `--metrics --webrender`, cada clipe passa por cópia, exportação direta, exportação direta e cópia. Cada passagem abre um perfil temporário novo. O campo `trial` identifica a dupla de comparação. A primeira notificação com tempo do vídeo de pelo menos um segundo define `startup_ms`. Os contadores `startup_frames` e `startup_dropped` incluem essa notificação. Os campos `steady_frames` e `steady_dropped` registram a diferença até o fim. O campo `steady_p99_ms` mede o intervalo de notificações nessa segunda parte. A divisão ajuda a localizar as pausas, sem atribuir uma causa a elas.

Para reproduzir o resumo a partir de um relatório da versão 0.30.0, execute `python3 tools/efficiency.py docs/firefox-0.30.0.json`. A ferramenta verifica o par de rotas de cada clipe, a duração, o total de quadros e a assinatura final. A CPU é a soma dos milissegundos de processamento dividida pela duração observada em segundos. A potência média da placa é ponderada pela duração das amostras. O resumo exibe `n/d` se faltar a medição em alguma passagem.

## Transferências observadas

Na rota adaptativa, o relatório de 0.27.0 separa os quadros em quatro grupos. A soma deve coincidir com o total do clipe.

| Campo | Destino da conversão |
| --- | --- |
| `direct_frames` | O shader escreve nos planos finais, em uma alocação ou em três. |
| `staged_frames` | O shader escreve em um buffer intermediário. A CPU copia os três planos finais. |
| `cpu_host_frames` | O Vulkan entrega Y ao destino e UV a uma área temporária da CPU. |
| `cpu_staged_frames` | A CPU lê UV diretamente do buffer intermediário. Só Y requer uma cópia antes da montagem da imagem. |

Sem `PROBOOK_VIDEO_TRACE=1`, o decodificador consulta o relógio de CPU da thread durante a calibração e deixa de consultá-lo enquanto usa a rota escolhida. Continua medindo o tempo decorrido de cada transferência para detectar atrasos. Em 600 quadros estáveis, o [teste da política](../tests/adaptive.c) exige 40 quadros com medição de CPU em vez de 600. A troca entre uma alocação e três reinicia a calibração mesmo quando as dimensões e os passos de linha não mudam. Com diagnóstico, todos os quadros continuam medidos. A redução de consultas não é uma medida de economia na bateria.

`view_pairs_created` e `view_pairs_reused` contam pares de vistas Y e UV usados pelo shader. A soma deve coincidir com `gpu_frames`. Essas vistas descrevem as imagens existentes na GPU. Reutilizá-las poupa chamadas ao driver. A contagem não mede tráfego de memória. A rota `direct` do WebRender com janela tem outra função e usa DMA-BUF no Linux.

## Custos de importação em 0.30.0

Quando a importação direta da memória do navegador falha na conversão por CPU, as próximas 59 conversões por essa rota usam o caminho intermediário. Depois o decodificador pode tentar de novo. Uma troca de tamanho, passo das linhas ou disposição dos planos reinicia o controle. A contagem `cpu_import_skips` mede tentativas evitadas. O número de cópias ainda depende do suporte do driver e do alocador.

A opção `--bridge` de `tools/firefox_codec.py` registra em uma lista separada o ensaio com o segundo dispositivo Vulkan. O resumo exige os mesmos clipes, durações, assinaturas e totais da passagem de referência. As médias de CPU da sessão e a potência da placa inteira têm abrangências diferentes. Consulte os [resultados da rodada](validacao.md#resultados-de-0300) antes de escolher a rota.
