# Leitura ProBook no Firefox

Na imagem experimental `probook-i2c.img`, abra **Firefox** e navegue normalmente. Quando o conteúdo já vem no HTML, a extensão monta a página no próprio navegador. A barra de endereço continua mostrando o endereço do site.

![Firefox no Haiku com um artigo local no tema Blog, o seletor de tema, o menu Seções e os botões Sempre original aqui e Abrir original](leitura.png)

## Como escolher o que abrir

| O que você quer | Onde clicar |
| --- | --- |
| Ir a um capítulo | Em **Seções**, escolha um título para saltar até ele. A tecla Esc fecha a lista. |
| Assistir a um vídeo, entrar na conta ou usar o carrinho agora | **Abrir original** recarrega a página com os recursos do site. |
| Usar sempre o site completo | **Sempre original aqui** salva a preferência e abre o original. |
| Experimentar a leitura em uma página original | No botão de extensões do Firefox, abra **Leitura ProBook** e clique em **Ler esta página**. |
| Experimentar outro tema | Use o seletor ao lado do nome do site. A mudança vale apenas para o documento aberto. |
| Fixar um tema | Escolha um tema e clique em **Salvar tema** na barra da página. Também é possível usar **Salvar e aplicar** no menu da extensão. |
| Apagar a preferência | Escolha **Automático** e clique em **Salvar tema**. No menu da extensão, use **Escolher pelo conteúdo** e **Salvar e aplicar**. |

A regra vale para o nome exato do servidor, em HTTP e HTTPS e em qualquer porta. Por exemplo, `loja.exemplo.org` e `www.exemplo.org` podem ter regras diferentes. As escolhas ficam no perfil local do Firefox. Um sistema iniciado pela mídia de teste pode perder o perfil ao reiniciar o Haiku. Ao trocar o tema em leitura, o navegador mantém o documento e tenta preservar a posição do parágrafo visível. A detecção automática continua determinando a estrutura. Por exemplo, o preço de um produto continua disponível se você experimentar a tipografia de Blog. A troca entre leitura e original recarrega a página. Os atalhos de **Seções** usam o próprio documento e preservam a leitura. Salve o que estiver digitando antes de trocar.

## O que entra na página

O [extrator](../reader/extract.js) lê títulos, metadados, JSON-LD e elementos do documento. **Blog** prioriza o texto de um artigo. **Jornal** destaca a manchete e separa as matérias. **Loja** distingue um catálogo de uma página de produto e pode destacar o preço individual. **Currículo** separa experiência, formação e habilidades. **Texto simples** é a opção geral. A detecção pode errar. Confirme preço, estoque e condições no original antes de comprar.

Em artigos com três ou mais títulos de nível 2, **Seções** reúne até 80 atalhos. O leitor preserva identificadores de subtítulos e referências e cria os destinos que faltam. O tema Loja usa o espaço para os produtos. [Veja o menu aberto no Firefox do Haiku](secoes.png).

Se o HTML tiver pouco texto, o leitor procura o conteúdo estruturado que o servidor já enviou em JSON-LD. Usa o corpo de um artigo apenas quando o próprio artigo indica acesso gratuito. Pode montar até 40 itens de um catálogo com nome, link e preço. Os dados são tratados como texto. Nenhum script da loja precisa rodar para gerar esses itens.

O [filtro](../reader/background.js) usa o primeiro KiB para reconhecer a codificação e decodifica os demais blocos conforme chegam. O extrator recebe o texto completo ao fim da resposta. A exibição aguarda o fim da análise. Respostas antigas de outra navegação na mesma aba são descartadas. Reconstrói links, parágrafos, listas, citações, blocos de código, tabelas e até 12 imagens com carregamento sob demanda. Descarta estilos do site, scripts, formulários e players na prévia. Usa [estilos locais](../reader/reader.css). O Firefox conserva a configuração normal de animação.

- O filtro trata navegações principais HTTP ou HTTPS por GET com resposta 200 em HTML. Janelas privativas, downloads, POST e outros tipos de conteúdo ficam de fora.
- A primeira URL aberta junto com o processo do Firefox pode chegar antes da inicialização da extensão. Nesse caso, use **Ler esta página** ou recarregue depois de abrir o navegador.
- Sites que constroem a página com JavaScript podem mostrar apenas um título ou um aviso. **Abrir original** faz um novo pedido ao site. Uma página que precisa de interação frequente é candidata a **Sempre original aqui**.
- Acima de 3 MiB de HTML, a extensão oferece o original. Na cópia do documento, o leitor limita a travessia a 42 mil nós visitados, 14 mil nós mantidos e 55 níveis de profundidade. A página sinaliza cortes. Elementos decorativos descartados deixaram de consumir o limite de nós mantidos. Esses limites controlam o trabalho local. O navegador ainda recebe a resposta.

## Acesso e instalação

A extensão tem acesso amplo às páginas HTTP e HTTPS para ler e substituir o documento principal. A extração é local. O site ainda recebe a visita, inclusive os cookies aplicáveis. Imagens podem gerar pedidos a outros servidores. A leitura não oferece isolamento de segurança ou navegação anônima.

O [pacote experimental](../native/build.sh) instala o arquivo XPI local no diretório de extensões da aplicação Firefox. A [compilação do HaikuPorts](https://github.com/haikuports/haikuports/blob/e739e3070ea3e7fee0b11f358232be2957b2ed09/www-client/firefox/additional-files/mozconfig_native#L21-L24) permite extensões sem assinatura nesse diretório. O pacote define `extensions.autoDisableScopes` como 11 em vez de 15. Isso permite ativação automática de **todas as extensões incluídas nesse diretório da aplicação**. Os outros escopos mantêm a desativação automática. A alteração fica na imagem experimental do Haiku. Para desativar o leitor no perfil, abra `about:addons` e desative **Leitura ProBook**.

## Testes reproduzíveis

Com Chromium ou Google Chrome no Linux, `python3 -m unittest discover -s tests -p test_reader.py` verifica a extração usando o DOM, além da montagem reproduzível do XPI. Com Node.js, o mesmo comando também testa a separação de abas e de sites, a remoção de preferências, o limite de tamanho e as respostas que devem passar sem alterações. Os exemplos de teste são locais. A verificação de imagens usa o Firefox real no Haiku em QEMU, com um servidor no próprio sistema convidado e sem placa de rede. O [teste](../tools/webtest.py) abre uma página local de partida, aguarda a inicialização das extensões e visita o primeiro artigo. A automação clica nos botões, confere os pedidos recebidos pelo servidor e reinicia o Firefox com o mesmo perfil para verificar a regra salva.

Na execução da versão 0.14.0, a automação passou de **Automático** para **Leitura** e voltou a **Automático** pelo teclado. Conferiu a mudança de cor nas capturas da tela. O servidor viu o pedido do artigo e só recebeu os pedidos de CSS e vídeo depois da segunda requisição do artigo, ao clicar em **Abrir original**. Na página seguinte, **Sempre original aqui** habilitou o script da página. Uma terceira URL desse mesmo servidor também executou o script depois da reabertura do Firefox. A extensão estava ativa. O teste confirma a sequência de carregamento. A [medição de CPU](graficos.md#cpu-com-o-artigo-parado) compara as duas apresentações na VM. A economia de energia no notebook ainda precisa ser medida.
