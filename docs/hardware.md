# Matriz do 18Z98LA

Configuração de referência da [HP Brasil](https://www.hp.com/br-pt/shop/probook-x360-435-g7-18z98la.html) com Ryzen 5 4500U, 16 GB DDR4, Radeon integrada, NVMe de 256 GB e tela tátil Full HD de 13,3". O relatório do próprio equipamento tem prioridade em caso de divergência.

| Componente | Evidência no Haiku R1/beta6 | O que falta comprovar |
| --- | --- | --- |
| CPU, UEFI e SSD | Imagem x86_64, carregador EFI e `nvme_disk` | ACPI da HP, inicialização real, estabilidade e desempenho |
| Radeon Renoir | [radeon_hd](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp) lista 0x1636 e 0x1638 | ID real, funcionamento do acelerador, brilho, HDMI, DisplayPort e vídeo 3D |
| Intel AX200 | [iaxwifi200](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/drivers/network/wlan/iaxwifi200/dev/pci/if_iwx.c) lista 8086:2723. A imagem inclui `intel_wifi_firmwares` | Carregamento do firmware, associação, velocidade e reconexão |
| Bluetooth 5 | Pilha e servidor Bluetooth na imagem | Adaptador USB, firmware, pareamento e perfis de áudio |
| Teclado, touchpad e touchscreen | USB HID, PS/2, `i2c_elan` e [pch_i2c](https://github.com/haiku/haiku/blob/r1beta6/src/add-ons/kernel/busses/i2c/pch/pch_i2c_acpi.cpp) com AMD0010 e AMDI0010 | Verificar barramento, IDs, ponteiro, gestos, teclas Fn e iluminação |
| Áudio, câmera 720p | `hda` e `usb_webcam` | Codec, microfones, conector, áudio HDMI e formato de captura |
| Bateria e tampa | `acpi_battery`, botões ACPI | Carga, autonomia, temperatura, suspensão e retomada |
| USB-A, USB-C e microSD | USB e SDHCI | Controlador específico do leitor, carga e modos alternativos da USB-C |
| Conversível e biometria | Teclado de tela PT-BR no pacote opcional `probook_teclado` | Sensor de rotação, modo tablet, caneta se presente, leitor de digitais e autenticação |

Os manifestos de [pacote](https://github.com/haiku/haiku/blob/r1beta6/build/jam/packages/Haiku) e [imagem](https://github.com/haiku/haiku/blob/r1beta6/build/jam/images/definitions/regular) permitem auditar os drivers. A presença de código ou firmware não comprova suporte físico.

## Experimento com HID sobre I²C

O [driver original](https://github.com/haiku/haiku/tree/r1beta6/src/add-ons/kernel/drivers/input/i2c_hid) procura `PNP0C50` em HID ou CID de um dispositivo I²C enumerado pela ACPI. Não apareceu na pasta de drivers de entrada da mídia oficial testada. O [patch independente](../patches/0001-i2c-probook.patch) é aplicado somente à cópia usada para compilar esse módulo.

- Lê o descritor antes de usar o registrador de comandos para reiniciar o dispositivo.
- Verifica tamanhos, limita botões e interruptores de digitalizador e retira a gravação automática de descritores em /tmp.
- Mantém o dispositivo ligado enquanto há usuários e dá preferência ao driver ELAN específico em caso de coincidência.

O módulo usa a leitura periódica do driver original. Não implementa multitoque nativo, rotação ou suspensão. Depende de o barramento I²C aparecer no Haiku. Não força IDs nem limita a seleção ao modelo HP. Se o controlador não aparecer, compare o inventário do outro sistema com o relatório do Haiku antes de trabalhar no driver de toque.

## Registro do primeiro teste

Em QEMU Q35 com KVM, OVMF, dois processadores virtuais e 2 GB de RAM, as duas imagens chegaram ao desktop, abriram o painel e geraram relatórios. Confirmamos `i2c_hid` na pasta de drivers somente na segunda. A VM usou framebuffer e não informou brilho. Nenhum dispositivo HID sobre I²C físico foi exercitado. Não houve instalação em SSD.

## Testes da versão 0.2.0

O comando `python3 tools/probook.py verify` usa o mesmo arquivo de imagem por dois barramentos distintos. Em cada boot, confere a origem de /boot dentro da VM, a composição da imagem e o relatório nativo. A variante experimental também recebe cliques de um tablet USB emulado no teclado de tela. O teste digita “Açãx”, apaga o x, digita “o” e pressiona Enter e verifica se o Terminal recebeu “Ação”. Isso testa o caminho entre o apontador, o teclado virtual e o servidor de entrada.

O teste NVMe inicia a imagem em um disco emulado. Ele não realiza uma instalação no SSD nem verifica o controlador, o firmware ou o painel tátil da HP.
