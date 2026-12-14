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

## Teste dirigido da versão 0.5.0

Se já testou a versão 0.4.0, use somente **probook-i2c.img**. Escolha Brazilian (ABNT2) na tela inicial e entre em *Try Haiku*. Abra o **ProBook** e use o mouse USB para os botões do painel. Faça tudo na mesma inicialização, sem fechar o painel.

1. Salve um relatório antes de usar o touchpad e a tela.
2. **Tela** — toque com um dedo uma vez em cada alvo, levantando o dedo entre os toques. Não repita os que falharem. Anote quantos ficaram verdes e os três contadores. O esperado é **Principal 9, Secundário 0, Liberações 9**. Confira também se um toque em **Reiniciar teste** basta para zerar o painel.
3. **Touchpad** — mova o ponteiro devagar e depois rapidamente. Anote se ainda há pausas. Deixe o ponteiro dentro da área azul e pressione uma vez o canto inferior esquerdo, depois o direito, soltando a cada vez. Anote qual contador avançou em cada clique. Por fim dê dois toques leves rápidos com um dedo, sem pressionar mecanicamente, e anote quantos cliques foram registrados. Se necessário, zere com o mouse USB entre as etapas. **Liberações** inclui ambos os botões.
4. **Microfone** — feche o Gravador e clique em **Testar microfone (4 s)**. Fale até aparecer o resultado. Anote a mensagem. Só depois use **Abrir gravador**, mesmo se o painel indicar silêncio. Grave alguns segundos, pare e confira se o botão de reprodução ficou disponível e se dá para ouvir sua voz. Essa ordem permitiu gravar na máquina virtual. O resultado no HP ainda é desconhecido.
5. Salve o segundo relatório pelo botão do mesmo painel após o resultado. Guarde os dois arquivos fora da mídia de boot, na ordem, com as observações dos testes. Não é preciso compartilhar áudio.

O comando `python3 tools/interval.py antes depois` compara os arquivos no Linux. Use arquivos do mesmo boot e na ordem indicada. O comparador rejeita versões diferentes e contadores que diminuíram, mas não detecta todo reinício. Em `ELAN-events`, `primary` e `secondary` contam acionamentos por caminho e `up` conta apenas as liberações do botão principal no driver. `slow20ms` conta leituras de pelo menos 20 ms por dispositivo. Consulte `max_us` diretamente no relatório para a leitura mais longa desde o início. O painel conta os eventos recebidos na área de teste, inclusive os do mouse USB.

O comando `probook-audio` consulta a entrada padrão. Só `probook-audio --test` ou o botão do painel iniciam a medição. O campo `audio_test` do relatório do painel distingue ausência de dados (`no_buffers`), dados praticamente constantes (`flat`), sinal baixo (`low`) e variação maior (`signal`). Ruído também pode gerar variação. Abrir outra janela do painel ou executar `probook-report` pelo Terminal não recupera o resultado da janela original.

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
