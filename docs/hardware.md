# Matriz do 18Z98LA

Configuração de referência da [HP Brasil](https://www.hp.com/br-pt/shop/probook-x360-435-g7-18z98la.html) com Ryzen 5 4500U, 16 GB DDR4, Radeon integrada, NVMe de 256 GB e tela tátil Full HD de 13,3". O relatório do próprio equipamento tem prioridade em caso de divergência.

| Componente | Evidência no Haiku R1/beta6 | O que falta comprovar |
| --- | --- | --- |
| CPU, UEFI e SSD | Imagem x86_64, carregador EFI e `nvme_disk` | ACPI da HP, inicialização real, estabilidade e desempenho |
| Radeon Renoir | [radeon_hd](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp#L506-L659) inclui 0x1636 em trecho desativado. O HP usou framebuffer | [Sonda PCI e progresso da GPU](graficos.md), brilho, HDMI, DisplayPort e aceleração |
| Intel AX200 | [iaxwifi200](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/network/wlan/iaxwifi200/dev/pci/if_iwx.c) lista 8086:2723. A imagem inclui `intel_wifi_firmwares` | Carregamento do firmware, associação, velocidade e reconexão |
| Bluetooth 5 | Pilha e servidor Bluetooth na imagem | Adaptador USB, firmware, pareamento e perfis de áudio |
| Teclado, touchpad e touchscreen | USB HID, PS/2, `i2c_elan` e [pch_i2c](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/busses/i2c/pch/pch_i2c_acpi.cpp) com AMD0010 e AMDI0010 | Verificar barramento, IDs, ponteiro, gestos, teclas Fn e iluminação |
| Áudio, câmera 720p | `hda` e `usb_webcam` | Codec, microfones, conector, áudio HDMI e formato de captura |
| Bateria e tampa | `acpi_battery`, botões ACPI | Carga, autonomia, temperatura, suspensão e retomada |
| USB-A, USB-C e microSD | USB e SDHCI | Controlador específico do leitor, carga e modos alternativos da USB-C |
| Conversível e biometria | Teclado de tela PT-BR no pacote opcional `probook_teclado` | Sensor de rotação, modo tablet, caneta se presente, leitor de digitais e autenticação |

Os manifestos de [pacote](https://github.com/haiku/haiku/blob/r1beta6/build/jam/packages/Haiku) e [imagem](https://github.com/haiku/haiku/blob/r1beta6/build/jam/images/definitions/regular) permitem auditar os drivers. A presença de código ou firmware não comprova suporte físico.

## Identificadores do equipamento testado no Linux

Esta tabela resume os componentes úteis ao desenvolvimento. O inventário completo fica em `reports/` na máquina de trabalho. Veja abaixo o resultado do primeiro teste físico completo da imagem experimental.

| Componente | Evidência no Linux | Prioridade no primeiro boot |
| --- | --- | --- |
| SSD e USB | NVMe `1c5c:1339`, dois xHCI `1022:1639` | Conferir se o SSD aparece no DriveSetup sem alterar o disco. Testar as portas USB. |
| Vídeo | Radeon `1002:1636` | Conferir a resolução, o brilho e o caminho em `/dev/graphics`. |
| Rede | Wi-Fi `8086:2723` com `iwlwifi`, USB `8087:0029` | Verificar a AX200 e testar separadamente o Bluetooth. |
| Áudio | Controladora `1022:15e3`, Realtek ALC236, HDMI `1002:1637` | O [driver HDA](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp) lista a controladora AMD. Testar alto-falantes, entrada, fone e HDMI. |
| Entrada | DesignWare, `AMDI0010`, `ELAN071B`, `ELAN2513` | Verificar os dois registros e testar cada superfície separadamente. |
| Sensores | `1022:15e4` com `pcie_mp2_amd` e três entradas `hid-sensor-hub` | Investigar o [AMD Sensor Fusion Hub](https://docs.kernel.org/6.2/hid/amd-sfh-hid.html) para rotação. O inventário não identifica os sensores individuais. |
| Leitor de cartões | `10ec:522a` com `rtsx_pci` | Não presumir suporte pelo SDHCI. Testar com cartão de dados descartáveis. |
| Outros USB | `05c8:03dc` e `06cb:00df` | Conferir a [câmera HD e o periférico Synaptics](https://askubuntu.com/questions/1359097/wacom-tablet-not-detected-ubuntu-20-04-hp-probook-x360-435-g7) no listusb. |

## Experimento com HID sobre I²C

A coleta mostra dois dispositivos com o identificador de compatibilidade `PNP0C50`, ambos ligados ao `i2c_hid_acpi` no Linux. O [i2c_elan da base](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/input/i2c_elan/Driver.cpp) não inclui esses dois nomes na lista de identificação. O [i2c_hid original](https://github.com/haiku/haiku/tree/r1beta6/src/add-ons/kernel/drivers/input/i2c_hid) não estava instalado na mídia oficial testada.

Um [relato sobre o mesmo modelo](https://forums.linuxmint.com/viewtopic.php?p=2721510) associa `ELAN071B` ao touchpad e `ELAN2513` à tela. O inventário registra os nomes ACPI e os IDs HID separadamente, por isso o módulo não exige uma correspondência individual entre as listas.

- O [primeiro patch](../patches/0001-i2c-probook.patch) corrige a leitura do descritor antes do reset, limita tamanhos e contagens, evita gravar descritores em /tmp e mantém o dispositivo ligado enquanto há usuários.
- Desde a versão 0.3.0, o [segundo patch](../patches/0002-elan-probook.patch) exige o identificador compatível e um dos dois nomes ACPI. Antes de reiniciar o dispositivo, o [filtro](../native/ProBookELAN.h) confere se o descritor informa `04f3:312c` ou `04f3:2ad8`. Outros modelos com os mesmos IDs também podem ser selecionados.
- O módulo preserva o modo de entrada escolhido pelo firmware. A leitura continua periódica. O módulo não implementa gestos multitoque, rotação ou suspensão.
- O marcador `probook/elan` identifica o registro do dispositivo pelo módulo. Ele antecede a validação do descritor e a criação de um caminho de entrada. A presença do marcador não garante que a superfície responde.

## Registro do primeiro teste

Em QEMU Q35 com KVM, OVMF, dois processadores virtuais e 2 GB de RAM, as duas imagens chegaram ao desktop, abriram o painel e geraram relatórios. Confirmamos `i2c_hid` na pasta de drivers somente na segunda. A VM usou framebuffer e não informou brilho. Nenhum dispositivo HID sobre I²C físico foi exercitado. Não houve instalação em SSD.

## Testes da versão 0.2.0

O comando `python3 tools/probook.py verify` usa o mesmo arquivo de imagem por dois barramentos distintos. Em cada boot, confere a origem de /boot dentro da VM, a composição da imagem e o relatório nativo. A variante experimental também recebe cliques de um tablet USB emulado no teclado de tela. O teste digita “Açãx”, apaga o x, digita “o” e pressiona Enter e verifica se o Terminal recebeu “Ação”. Isso testa o caminho entre o apontador, o teclado virtual e o servidor de entrada.

O teste NVMe inicia a imagem em um disco emulado. Ele não realiza uma instalação no SSD nem verifica o controlador, o firmware ou o painel tátil da HP.

## Teste físico da versão 0.3.0

O HP iniciou a imagem experimental em 1920 × 1080 a 60 Hz pelo framebuffer. O painel não obteve o brilho. O mouse USB funcionou com mousepad e a reprodução de som foi confirmada. A captura pelo microfone ainda não foi testada. A bateria principal informou carga e estado de descarga. A segunda entrada ACPI não comprova que exista outra bateria física.

O teclado produziu ç, mas os símbolos e os acentos corresponderam ao [mapa português](https://github.com/haiku/haiku/blob/r1beta6/src/data/keymaps/Portuguese.keymap). O mapa brasileiro desejado é [Brazilian (ABNT2)](https://github.com/haiku/haiku/blob/r1beta6/src/data/keymaps/Brazilian%20%28ABNT2%29.keymap). O nome abreviado Brazilian também existe, mas é um [apelido do mapa US-International](https://github.com/haiku/haiku/blob/r1beta6/src/data/keymaps/Jamfile).

O relatório encontrou o USB `8087:0029`. Na busca Bluetooth, o título `Unknown|ServerFailed` veio de [LocalDevice::GetFriendlyName](https://github.com/haiku/haiku/blob/r1beta6/src/kits/bluetooth/LocalDevice.cpp). A solicitação do nome do adaptador local não obteve a resposta esperada. A captura não distingue falha de comunicação, firmware ou inicialização do adaptador.

Os dois ELAN foram registrados. O módulo publicou uma entrada de mouse e três de tablet, mas nem o touchpad nem a tela responderam. Esses caminhos representam interfaces lógicas. A quantidade de caminhos não indica quantas superfícies físicas existem.

## Alterações da versão 0.4.0

O [terceiro patch](../patches/0003-elan-input.patch) tenta leitura direta do fluxo de entrada, como na [rotina de leitura HID do Linux](https://github.com/torvalds/linux/blob/master/drivers/hid/i2c-hid/i2c-hid-core.c). Mantém o endereço de registro para ler os descritores. A consulta periódica tenta no máximo uma leitura a cada 8 ms por dispositivo e aguarda 50 ms após erro de transporte. Não há interrupção GPIO nesta implementação.

Cada identificador de relatório tem uma fila para até oito pacotes, com descarte do mais antigo quando cheia. O consumidor recebe uma cópia separada. As mudanças visam evitar que um leitor sobrescreva os dados de outra interface. Os testes com pacotes sintéticos verificam tamanhos, filas, isolamento e descarte. Somente o teste físico poderá indicar se isso resolveu o problema.

A validação local incluiu os quatro boots em QEMU, a digitação de `açãoé-=` pelo teclado emulado e o teste do teclado virtual. O botão do gravador abriu o SoundRecorder. A VM de teste não tem placa de som nem os dois ELAN.

## Teste físico da versão 0.4.0

O teclado funcionou após selecionar Brazilian (ABNT2) na tela inicial. O usuário já havia usado o Wi-Fi e não repetiu esse teste. Na primeira sessão, sem testar as superfícies, os contadores de pacotes ficaram estáveis. O Gravador indicou gravação com a entrada HD Audio selecionada, mas ao parar não ofereceu reprodução nem solicitou salvar ao sair. Os dois caminhos HDA presentes nos relatórios não permitem identificar se houve captura de amostras.

Na segunda sessão, dedicada às superfícies, a diferença entre os dois relatórios foi a seguinte.

| Dispositivo | Caminho com atividade | Leituras | Pacotes adicionais | Entregas adicionais |
| --- | --- | ---: | ---: | ---: |
| Touchpad ELAN 04f3:312c | `/dev/input/mouse/i2c/0` | 4630 | 526 | 526 |
| Tela ELAN 04f3:2ad8 | `/dev/input/tablet/i2c/2` | 460 | 122 | 122 |

O contador da tela passou de 47 para 169 pacotes. Um erro de transporte da tela já constava na primeira coleta. Durante o intervalo, nenhum dos dois dispositivos registrou novo erro, pacote inválido ou descarte de fila. Uma entrega pode representar movimento, pressão ou liberação. Essas contagens não medem cliques nem permitem explicar a diferença no número de leituras.

O ponteiro acompanhou o dedo na tela, mas foi preciso tocar quatro ou mais vezes para acionar um botão. O touchpad apresentou pausas e cliques inconsistentes ao toque duplo leve e ao pressionar os cantos inferiores. A ordem dos botões permanece por confirmar. O servidor Bluetooth apareceu em execução na segunda sessão. O pareamento segue pendente.

## Alterações da versão 0.5.0

O [quarto patch](../patches/0004-elan-clicks.patch) considera o comportamento do [componente de entrada para tablet](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/input_server/devices/tablet/TabletInputDevice.cpp), que ignora eventos sem contato. Para um dedo na coleção de tela tátil, o driver envia o botão principal ao encostar e uma liberação na última posição válida ao levantar. O caminho de mouse do touchpad conta novos acionamentos por botão, preservando o mapeamento do dispositivo. O tratamento pressupõe que o firmware informe os cliques. Não implementa reconhecimento de gestos.

Após um pacote válido, a próxima consulta pode começar a partir de 4 ms do início da anterior. Em repouso, o intervalo mínimo continua em 8 ms. Após erro, o driver aguarda 50 ms. A duração das leituras e os acionamentos agora aparecem no relatório. O [roteiro de teste](validacao.md#validação-da-versão-060) separa os eventos do driver dos recebidos pelo painel.

O teste de microfone consulta a entrada padrão do Media Kit e só inicia captura sob comando. Durante quatro segundos, mede a variação por canal em cada bloco recebido. Não salva as amostras. Ainda é preciso validar o microfone, a latência e os cliques no ProBook.

### Validação em máquina virtual

As duas imagens iniciaram por USB e por NVMe com UEFI no QEMU. Os contadores do painel registraram nove cliques principais, um secundário e dez liberações via dispositivo virtual. O QEMU não reproduz os dois ELAN do HP.

Em um teste separado com HDA emulado, o Gravador abriu, mas terminou a primeira tentativa com a reprodução desabilitada. Na base usada, [BMediaRecorder::Start](https://github.com/haiku/haiku/blob/r1beta6/src/kits/media/MediaRecorder.cpp) inicia o relógio de uma entrada que também é fonte de tempo. O [MultiAudioNode](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/media/media-add-ons/multi_audio/MultiAudioNode.cpp) exige o estado `B_STARTED` para enviar dados. O botão do painel solicita também a partida desse nó de entrada.

Com essa mudança, o painel distinguiu silêncio de um tom sintético de 440 Hz. Ao reabrir o Gravador após o teste do painel, a reprodução ficou disponível mesmo com a entrada silenciosa. Com o tom, o Gravador exibiu a forma de onda e o cursor de reprodução avançou. O procedimento não altera o aplicativo Gravador nem confirma qual microfone físico está selecionado.

## Teste físico da versão 0.5.0

Quatro relatórios do mesmo boot permitem separar as etapas. Os valores da tabela são diferenças entre coletas consecutivas. As leituras lentas levaram pelo menos 20 ms e incluem os períodos em que a superfície estava em repouso.

| Etapa | Pacotes da tela | Pacotes do touchpad | Leituras lentas da tela | Leituras lentas do touchpad |
| --- | ---: | ---: | ---: | ---: |
| Nove alvos | 40 | 0 | 77 de 758 | 5 de 5385 |
| Touchpad | 0 | 1661 | 96 de 1033 | 13 de 7313 |
| Áudio | 0 | 0 | 86 de 2751 | 30 de 7163 |

O usuário tentou os nove alvos uma vez e viu aproximadamente metade ficar verde. O driver entregou 39 movimentos da tela e contou seis acionamentos e seis liberações. No touchpad, contou seis acionamentos principais, seis liberações do principal e um acionamento secundário. Houve pausas recorrentes de aproximadamente um segundo, intercaladas com alguns segundos de movimento fluido. Não houve descarte de fila. O único erro de transporte novo ocorreu na tela durante a etapa de áudio.

Antes dos testes, o máximo acumulado já era de 500453 µs no touchpad e 1000963 µs na tela. A duração de cada pausa percebida não foi medida. A entrada padrão anunciou dois canais e 192000 Hz. O teste do painel recebeu blocos com variação inferior a um milésimo da amplitude de referência por bloco (`flat`). Na gravação posterior, o Gravador mostrou forma de onda e controles ativos, mas a voz não foi ouvida. A posição do volume na captura não indica o ganho usado durante a reprodução. Ao parar, o [Gravador](https://github.com/haiku/haiku/blob/r1beta6/src/apps/soundrecorder/RecorderWindow.cpp) desconecta o controle do reprodutor e o [controle de volume](https://github.com/haiku/haiku/blob/r1beta6/src/apps/soundrecorder/VolumeSlider.cpp) aparece no mínimo. As medições cobrem momentos distintos.

## Alterações da versão 0.6.0

O [quinto patch](../patches/0005-amdi0010-rx.patch) atua no [controlador I²C da base](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/busses/i2c/pch/pch_i2c.cpp). A implementação original habilita a interrupção de recepção antes de registrar a espera e pode aguardar 500 ms antes de conferir a fila. Os máximos observados são compatíveis com esse atraso, mas os relatórios não identificam a causa com certeza.

Na imagem experimental, o pacote `probook_i2c` fornece também `pch_i2c` no mesmo caminho do sistema. O [novo tratamento](../native/ProBookRx.h) é habilitado apenas para o controlador ACPI `AMDI0010`. Ele verifica os dados disponíveis, registra a espera antes de habilitar a interrupção e volta a consultar a fila a cada 2 ms se a notificação faltar. Preserva o limite de 500 ms por espera sem dados. O marcador `probook/i2c AMDI0010-rx` no relatório identifica o registro do controlador modificado. O pacote experimental usa o atributo `system_package` porque o [packagefs](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/file_systems/packagefs/package/PackageNode.cpp) dá precedência ao pacote do sistema e, em caso de empate, ao arquivo mais recente. A verificação de boot confere o marcador no binário visível. A mudança pode afetar outros periféricos desse controlador. A imagem básica mantém o módulo original.

O painel registra os totais dos alvos e dos botões no momento de salvar. O teste de saída envia dois tons curtos ao mixer sem alterar o volume. O resultado `sent` não garante que os alto-falantes emitiram som.

Na máquina virtual, o painel registrou na mesma sessão nove alvos em nove cliques, depois um alvo em dois cliques sobre o mesmo ponto. O último arquivo guardou as duas rodadas mesmo após zerar a tela. Os testes do controlador simulam fila já preenchida, chegada antes de dormir, notificação perdida, despertar sem dados e prazo esgotado. O áudio emulado distinguiu a entrada silenciosa e os dois tons de saída foram medidos a 440 e 660 Hz. Esses testes não medem a latência física nem confirmam a captura de voz no HP.


## Alterações da versão 0.7.0

O [sexto patch](../patches/0006-amdi0010-fifo.patch) ajusta as leituras diretas com parada no AMDI0010. Cada comando de leitura ocupa uma vaga na fila de recepção até o consumo do byte correspondente. A [rotina de leitura](../native/ProBookRead.h) limita pedidos pela capacidade das duas filas, só solicita a parada no último byte e evita habilitar a interrupção de transmissão vazia nessas leituras. Uma transferência abortada ou um estouro de fila passa a ser tratado como erro. Os demais controladores preservam o caminho original.

O [simulador](../tests/pch_sim.cpp) executa a função `exec_command` extraída do código preparado para a imagem. Em uma simulação com os bytes já disponíveis e sem nova notificação, o caminho original acumulou 500 ms de espera para 16 bytes e 1 s para 64 bytes. O caminho novo consumiu os dados sem dormir. Esses valores são tempos de espera do modelo. Não incluem o tempo de transmissão do barramento real. A simulação também reproduziu o estouro de uma fila de recepção menor que a de transmissão. O teste inclui 144 combinações de tamanhos e chegada imediata ou gradual, além de falhas de transmissão e falta de dados.

Em mais 256 casos, o simulador injeta um evento em cada uma das 64 posições da leitura. Confere a chegada do byte enquanto a interrupção é habilitada, a perda de uma notificação, o aborto da transferência e a parada completa do periférico. A perda de uma notificação acrescenta uma espera de até 2 ms naquele byte. Na versão 0.7.0, um periférico parado podia atingir o limite de 500 ms por espera. Os testes verificam quanto foi lido antes da falha e se a próxima operação encontra o barramento liberado. Rode `python3 tools/check_controller.py --sanitize` após preparar as fontes para testar o controlador e o interpretador HID com ASan e UBSan.

No áudio, o painel e o [Gravador](https://github.com/haiku/haiku/blob/r1beta6/src/apps/soundrecorder/RecorderWindow.cpp) consultam a entrada padrão do Media Kit. Dois caminhos HDA não significam dois microfones. O [driver](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/audio/hda/hda_multi_audio.cpp) informa o mesmo nome HD Audio e só anuncia canais de entrada quando existe um fluxo de gravação.

O botão **Gravar e ouvir (4 s)** usa um trecho temporário em memória. O [reprodutor](../native/AudioReplay.h) remove a componente contínua e limita o pico de saída a 16% da escala digital. O ganho máximo era de oito vezes na versão 0.7.0. O trecho é enviado a 48 kHz após a captura. O volume global é preservado. Os testes passam por entradas de 8, 44,1, 48, 96 e 192 kHz. A verificação de áudio em QEMU usa um sinal sintético em arquivos temporários, sem dispositivos de áudio do host. O teste não determina se a entrada física do ALC236 está ligada ao microfone embutido.

## Alterações da versão 0.8.0

O [driver da tela](../patches/0007-elan-contacts.patch) procura o contato ativo em até 16 posições por quadro. Antes, só lia o primeiro indicador de toque e o primeiro par de coordenadas. No teste sintético com o primeiro dedo levantado e outro ativo na segunda posição, a leitura anterior perdia o novo toque. Os relatórios físicos de 0.5.0 não contêm o descritor HID nem a sequência de contatos. Ainda não sabemos se o HP produz esse padrão.

A [seleção de contato](../native/ProBookContacts.h) associa cada dedo às próprias coordenadas e acompanha o identificador durante um arrasto. Segue os [modos de relatório HID documentados pela Microsoft](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchscreen-packet-reporting-modes). No modo paralelo, ignora posições além da contagem válida. No híbrido, aguarda os pacotes de continuação do quadro. Uma nova contagem positiva substitui um quadro incompleto. Se houver tempo de varredura, ele deve coincidir nas continuações.

O Haiku continua recebendo um único ponteiro. Se o dedo anterior for levantado no mesmo quadro em que outro encostar, o driver entrega a liberação na última posição válida antes de entregar o novo clique. Se dois dedos estavam apoiados durante o arrasto, o segundo precisa sair da tela antes de iniciar outro clique. Na ausência de grupos de campos por dedo, o driver mantém a leitura simples. O caminho de mouse relativo do touchpad permanece igual ao da versão 0.7.0.

O [simulador HID](../tests/hid_sim.cpp) usa o interpretador de descritores, as coleções, os campos e a estrutura de movimento da revisão fixada do Haiku. Para nove pontos sintéticos, testa as 512 combinações de ordem entre o contato novo e a liberação anterior, em dois formatos de entrega. As 1.024 sequências conferem a posição de cada toque e cada liberação. Essa etapa termina no evento enviado pelo driver. A automação do painel em QEMU usa o ponteiro virtual e testa a interface separadamente.

Durante o teste no Linux, o LeakSanitizer encontrou 43 campos HID ainda alocados após destruir cinco descritores sintéticos. O [oitavo patch](../patches/0008-hid-item-lifetime.patch) libera esses campos ao destruir cada relatório HID e evita publicar campos que não couberam na lista. A quantidade de memória dependia da descrição do dispositivo. O teste não indicou uma perda por toque.

## Espera dos leitores ELAN

O [nono patch](../patches/0009-elan-wait.patch) usa o prazo da próxima leitura para evitar acordar os leitores a cada 3 ms enquanto o controlador ainda está aguardando. A espera em repouso é de 9 ms. Depois de um pacote válido, o prazo de acompanhamento continua em 4 ms. Quando um leitor encontra um pacote que pertence a outro, sinaliza a fila de destino. O leitor registra a espera antes de consultar a fila para cobrir a chegada de um pacote entre a consulta e o início do sono.

O [simulador](../tests/wait_sim.cpp) executa os métodos de espera e agendamento extraídos do código preparado do Haiku. Em oito segundos simulados sem entrada e com tempo de transação zero, as duas versões leram 889 vezes. A anterior fez 2.667 esperas e a atual fez 889. O modelo também verifica o limite solicitado pelo leitor, interrupções, remoção, disputa pelo controlador e um pacote entregue por outro leitor. A redução de esperas não mede economia de energia nem confirma a eliminação das pausas no hardware real.

## Entrada e áudio na versão 0.18.0

Nas leituras diretas do AMDI0010, o controlador passa a compartilhar um prazo entre todas as recargas da fila. O orçamento de espera é de 40 ms mais 250 µs por byte até o máximo de 500 ms. A consulta de registradores e descritores mantém seu prazo anterior. Se uma espera expirar com dados já disponíveis, as próximas esperas dessa leitura consultam a fila a cada 250 µs. A cadência normal volta no próximo pacote.

Para 64 bytes com todas as notificações perdidas no simulador, a espera acumulada cai de 128 ms para 17,75 ms. Sem receber dados, o orçamento se esgota em 56 ms. A simulação não inclui o agendamento do sistema real nem confirma a causa das pausas no HP.

O teste **Gravar e ouvir** escolhe o canal pela energia do sinal variável em janelas de 20 ms, descontando a janela mais forte de cada lado. Assim um clique isolado não se sobrepõe a uma gravação contínua de baixo volume no outro canal. O ganho da reprodução de teste sobe até 32 vezes, com o pico limitado a 16% da escala. O volume do sistema e o driver HDA permanecem inalterados. A presença da voz no microfone físico continua sem confirmação.

## Recuperação de toque na versão 0.19.0

Quando falta o evento de retirada do dedo, o próximo toque pode chegar com outro identificador. O [driver ELAN](../native/ProBookContacts.h) agora solta o contato anterior na última posição válida e entrega o novo toque na leitura seguinte. Para inferir essa troca, exige um relatório completo com contagem explícita, um único contato e um identificador diferente. Depois de vários dedos na tela, um dedo que permanece apoiado continua sem gerar um clique novo.

O [simulador HID](../tests/hid_sim.cpp) reproduz a perda da retirada em descritores com uma e duas posições e testa a transição de dois dedos para um. Um contato que reutilize o mesmo identificador sem enviar a retirada ainda pode parecer um arrasto. O teste cobre a tela. A origem das pausas do touchpad físico continua em investigação.

## Fila ELAN na versão 0.20.0

A [fila de relatórios](../native/ProBookPackets.h) do touchpad e da tela mantém oito posições pendentes e uma reservada ao consumidor. Ao retirar um pacote, troca a posição pronta pela posição liberada pelo consumidor anterior. A entrada ainda é copiada do buffer I²C, que o controlador reutiliza. O consumidor lê o pacote sem outra cópia. Nenhuma alocação é feita durante a entrega.

O [simulador HID](../tests/hid_sim.cpp) exercita 512 ciclos de sobrecarga com pacotes de 64 bytes. Confere a ordem de saída, o descarte dos mais antigos, a integridade da posição ativa e os três bytes de proteção usados pelo leitor HID. A mudança não altera a cadência do barramento. A pausa relatada no touchpad físico ainda precisa de confirmação.

## Espera do I²C na versão 0.21.0

Nas leituras diretas do AMDI0010, a espera começa em 2 ms. Se uma notificação expirar com bytes disponíveis, o próximo limite cai para 250 µs. Na segunda ocorrência consecutiva, cai para 100 µs. Uma interrupção normal ou uma espera sem novos dados restaura 2 ms. O controlador continua dormindo entre as consultas e o prazo total da leitura permanece o mesmo.

No [simulador](../tests/pch_sim.cpp), uma sequência de 64 bytes com todas as interrupções perdidas levou 8,45 ms de espera simulada, contra 17,75 ms na versão anterior. Com 16 bytes foram 3,65 ms. Uma parada depois de três perdas respeitou o orçamento de 56 ms para 64 bytes. O teste não reproduz o agendamento do HP nem identifica a causa das pausas de um segundo observadas no touchpad.

## Troca de contato em 0.22.0

Quando o primeiro dedo de um arrasto sai da tela, o driver continua ignorando o segundo dedo já apoiado. Antes, se a retirada desse segundo dedo e a chegada de um terceiro viessem no mesmo quadro HID, o terceiro toque também era ignorado até a tela ficar vazia. O [driver](../native/ProBookContacts.h) agora guarda o identificador do segundo dedo. Aceita o novo toque ao receber a retirada explícita do anterior e uma única nova posição válida com outro identificador.

O [ensaio](../tests/hid_sim.cpp) cobre as duas ordens de chegada nos descritores paralelos e híbridos, mantém o bloqueio do dedo apoiado e confere que o novo contato gera um clique. O ajuste se aplica à tela. As pausas do touchpad e a resposta dos botões mecânicos no equipamento continuam em investigação.

## Espera do ELAN em 0.23.0

Quando duas rotinas disputavam o mesmo relatório HID, a segunda podia dormir 3 ms mesmo que a primeira terminasse logo em seguida. O [patch](../patches/0010-elan-wakeup.patch) registra a espera antes de verificar o bloqueio, avisa quem aguarda ao liberar o relatório e desconta do prazo o tempo já gasto na transação I²C. Uma transação síncrona iniciada pode exceder o prazo. Nesse caso a rotina evita acrescentar outra espera.

No [simulador](../tests/wait_sim.cpp), a liberação injetada aos 80 µs acordou a rotina nesse instante. Em oito segundos ociosos, foram mantidas as 889 leituras e 889 esperas. O ensaio cobre a disputa pelo relatório, sem determinar a causa das pausas de aproximadamente um segundo no touchpad físico.

## Leituras do ELAN em 0.24.0

O [driver I²C](../patches/0011-elan-timing.patch) passa a esperar 4, 8, 16, 32 e depois 50 ms entre tentativas após leituras com erro. Uma transação bem-sucedida reinicia a sequência. As esperas normais em repouso e durante o movimento continuam iguais. Isso encurta a pausa programada depois de um erro isolado. O simulador verifica a sequência, o teto e o reinício. A causa das travadas físicas ainda precisa de confirmação.

O novo comando de leitura usa um identificador de versão próprio para manter o tamanho da estrutura consistente entre driver e coletor. As linhas `ELAN-bus` informam limites superiores para os percentis 95 e 99 do tempo de leitura do barramento, incluindo erros, desde a inicialização do dispositivo. Os limites são 1, 2, 4, 8, 16, 32 e 64 ms e o máximo observado. Zero indica ausência de amostras. Não são tempos entre o dedo e a tela. Os contadores dispensam o registro de coordenadas.

## Prazo de leitura do ELAN em 0.25.0

O controlador AMDI0010 podia aceitar bytes de uma leitura já vencida quando a rotina voltava de uma espera ou quando a fila permanecia abastecida. A [leitura](../native/ProBookRead.h) confere o prazo antes de emitir outro lote e antes de consumir os dados. A [espera](../native/ProBookRx.h) também verifica se houve aborto entre o registro da espera e a habilitação da interrupção de recepção. Assim evita dormir à espera de dados que já não podem chegar.

O [simulador](../tests/pch_sim.cpp) rejeitou 128 casos de aborto ou retorno tardio nas duas bases do Haiku. Também passaram os 256 cenários anteriores de recepção, interrupção perdida, aborto e bloqueio. Esses ensaios não medem o tempo de resposta do touchpad físico.

## Notificação do ELAN em 0.26.0

O touchpad e a tela compartilham o código de leitura HID. Um consumidor pode receber um relatório destinado a outro identificador do mesmo dispositivo. O código anterior notificava o destinatário assim que inseria o pacote na fila. Se o destinatário rodasse logo em outro núcleo, ainda poderia encontrar o bloqueio de transferência ocupado e esperar mais 3 ms.

O [patch de notificação](../patches/0012-elan-notify.patch) devolve o destinatário ao agendador. O agendador libera o bloqueio antes de acordá-lo e evita a notificação quando ele próprio já retirou o pacote. O [simulador](../tests/wait_sim.cpp) exercita essa ordem em 512 entregas entre consumidores, com uma leitura de barramento por pacote e sem espera de repetição. Os testes de repouso e de interrupção continuam valendo. A correção elimina essa oportunidade de atraso. As travadas de cerca de um segundo observadas no notebook continuam sem causa confirmada.

## Fim da leitura direta no AMDI0010

Após retirar o último byte da fila de recepção, o [driver](../native/ProBookRead.h) verifica de novo o estado do controlador e o prazo da operação. Antes, um aborto ou atraso durante a leitura do último lote podia passar por sucesso. O [simulador](../tests/pch_sim.cpp) injeta as duas falhas no início, no meio e no fim desse lote. O teste não mede a frequência dessas falhas no ProBook.

## Leituras lentas do ELAN em 0.27.0

Quando a consulta ao barramento I²C consome todo o intervalo programado, o [leitor de relatórios](../patches/0013-elan-overdue.patch) pode tentar novamente assim que a leitura termina. No simulador, consultas de 9 e 12 ms terminam sem os 3 ms adicionais. Se outro leitor ocupa a trava e ainda não existe prazo de consulta, a espera limitada e a notificação continuam ativas. A simulação não explica, por si só, as pausas de cerca de um segundo relatadas no HP.

## Toque e gestos em 0.28.0

O teste da versão 0.27.0 no ProBook teve cliques corretos no touchpad, sem rolagem nem toque de dois dedos, e uma tela tátil que selecionava uma área desde a posição anterior do ponteiro. O add-on de tablet do Haiku envia o botão antes do movimento. O [leitor de contatos](../native/ProBookContacts.h) agora entrega primeiro um movimento sem botão e depois o clique.

O touchpad estava no modo de mouse do firmware. O [patch 0014](../patches/0014-elan-touchpad.patch) pede o modo Precision Touchpad e publica `/dev/input/touchpad/i2c/0`. O add-on do próprio Haiku passa a tratar movimento, toque e rolagem. O [conversor](../native/ProBookTouchpad.h) acrescenta o toque de dois dedos e conserva o clique direito no canto inferior direito. As preferências **Input** do Haiku ajustam velocidade e rolagem.

O [teste](../tests/touchpad_sim.cpp) usa um descritor sintético e o código de gestos do Haiku r1beta6. O descritor real do ELAN 04f3:312c não foi coletado. O teste físico posterior confirmou a rolagem com dois dedos na 0.28.0. Se o ponteiro parar, use um mouse USB e crie `/boot/home/config/settings/kernel/drivers/probook_i2c` com a linha `gestures false`, depois reinicie. Em *Try Haiku* sem gravação persistente, volte à imagem 0.27.0.

## Ajustes da versão 0.29.0

O relato da 0.28.0 no notebook confirmou a rolagem com dois dedos e o toque na tela. Também apontou ponteiro lento no touchpad, ABNT2 inativo depois do seletor inicial, erro no YouTube aos 42 segundos e aquecimento durante o vídeo.

- **Ponteiro:** no primeiro início, a velocidade do touchpad passa de 65536 para 131072. Ajuste em **Input** se preferir.
- **ABNT2:** com o sistema em português, o primeiro início carrega o ABNT2. Nos seguintes, ele é recarregado somente se já for o mapa salvo.
- **Calor:** a sessão seleciona o modo de economia do Haiku e o Firefox recebe a preferência `media.av1.enabled=false`. Essa configuração não comprova que o turbo foi desativado ou que um site selecionou outro codec. O botão **Modo frio** no painel ProBook desliga a economia. O efeito na temperatura depende do módulo `amd_pstates`; o relatório registra se ele apareceu no syslog.
- **YouTube:** o Firefox permite reprodução automática com som em `www.youtube.com`. É a mudança que o relato associou à melhora, sem causa confirmada.
- **Menu da pena:** **Windows + M**, ou a tecla Menu em teclados que a tenham.

Ao abrir um menu com o mouse e continuar pelo teclado, o Enter pode acionar o item sob o ponteiro em vez do selecionado. É o comportamento do menu do Haiku; use a seta para a direita ou o lançador.

## Touchpad e energia em 0.30.0

O driver identifica durante a compilação se o complemento de entrada do Haiku já trata toques com dois dedos. Na beta 6 o driver emula o clique secundário. Na hrev60317 ele delega o clique ao complemento após validar a retirada dos dedos. Isso evita gerar o clique duas vezes e deixa o complemento aplicar as preferências de sensibilidade. A simulação cobre mudança de contato para palma, botão físico durante um pacote dividido e o tempo restante de uma leitura após receber dados de outro dispositivo. A latência do ELAN real continua sem medição nesta versão.

A sessão reaplica o modo salvo, inclusive baixa latência. Se a gravação falhar, o painel distingue a alteração temporária da persistida. O comparador mostra separadamente o agendador e a presença da mensagem do AMD P-States no log. A ausência da mensagem pode resultar da rotação do log. Para quantificar o efeito térmico é preciso medir temperatura e descarga na mesma carga.
