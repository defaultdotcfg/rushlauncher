# Changelog

## v0.4.5 — carros no ar corrigidos, opções de áudio e vídeo

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Correções
- **Carros no ar ou sem carroceria nos menus depois de uma corrida:** o jogo carregava alguns veículos duas vezes e a primeira cópia ficava esquecida na tela. Agora só o último carregamento monta o veículo.
- **Travamento da placa de vídeo entre corridas:** recursos que a iluminação ainda usava eram destruídos cedo demais; agora são mantidos enquanto estiverem em uso.
- **Proteções de memória** contra geometria solta e matrizes com lixo depois das corridas. Se algo ainda aparecer ou o jogo fechar, envie o relatório do launcher (**Ver log**).
- **Música que não voltava** depois de abrir uma caixa de equipamento: agora volta sozinha em até 20 segundos.

### Novidades
- **Dispositivo de áudio:** escolha por onde o jogo toca, nas opções de Áudio e no menu de pausa, com ajuste de **atraso Bluetooth**.
- **Dispositivo de vídeo:** com mais de um monitor, escolha em qual o jogo abre.
- **Log do launcher** separado em abas, com filtro.
- **Tela de abertura** menor, que sai assim que o jogo termina de carregar.
- **Balões:** a opacidade agora vale só para o fundo; o texto continua nítido.

## v0.4.4 — fim de corrida mais estável e correções visuais

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Correções
- **Fechamentos depois de várias corridas:** no fim da corrida o jogo às vezes lia dados inválidos e fechava sozinho. Agora essa tarefa é descartada e o jogo segue; o aviso fica no log. Itens de desenho com posição inválida também são ignorados em vez de aparecerem soltos na tela. **Se ainda fechar, envie o relatório do launcher** (Ver log), porque agora o log mostra em que ponto aconteceu.
- **Erros de memória da placa de vídeo** passam a registrar no log quanto de memória e de arquivo de paginação havia livre, para ajudar a achar a causa em placas AMD.
- **Tremor da imagem com FSR e DLSS** corrigido: o deslocamento do quadro agora acompanha o upscaler.
- **Sombras dos veículos e dos personagens** corrigidas na corrida.
- **Piscar nas bordas do menu** corrigido.
- **Cabeçalho e rodapé do menu principal** voltam a aparecer com **Pular intro** ligado.
- **Capturas (F11):** agora ficam na pasta `capturas`, e o botão **Apagar capturas** (Ver log) libera o espaço, já que cada uma pesa bastante.

### Online
- **Aviso:** o online é um recurso **experimental**, e hospedar direto pelo roteador pode ser instável (cada provedor tem restrições de porta próprias). Para a maioria dos jogadores, o mais fácil é o **Radmin VPN** (gratuito, sem limite de jogadores): conectado a ele, **não precisa ligar "Abrir a porta no roteador"**. Podem acontecer travamentos e desconexões enquanto os problemas são corrigidos.

### Agradecimentos
- Quem enviou relatórios e capturas depois das corridas; eles apontaram onde o jogo fechava.

## v0.4.3 — conquistas, salas da rede local no jogo e preparação mais rápida

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Novidades
- **Conquistas** no launcher (aba nova), no menu principal e no menu de pausa: progresso geral, barra em cada conquista e filtro entre todas, concluídas e não finalizadas. A lista aparece depois de abrir o jogo uma vez com o perfil.
- **Posição e aparência dos balões** (cantos da tela, sólidos ou transparentes) nas Configurações.
- **Balões com visual próprio:** a música aparece em uma cápsula com a capa em disco; a conquista, em um cartão com a cor do troféu; quem entra ou sai da sala, em uma pílula pequena no canto inferior direito.
- Na aba Playlist, o **balão de música** e os **avisos no jogo** ligam e desligam separadamente.
- **Tela de aviso legal** logo ao clicar em JOGAR, enquanto o jogo carrega.
- **Experimental** (aba Perfis, por perfil): **Desafios em 1/10 e ranqueado**. As metas dos desafios caem para um décimo e os ranqueados passam a contar pelas corridas normais, uma divisão por vez. Desligado, volta às metas originais; o que já foi concluído continua pago.

### Online
- **Jogo rápido** abre um menu com as salas da rede local, criar sala e **Entrar pelo IP copiado**; quem cria a sala pode usar **Copiar meu IP**.
- A aba Online do launcher ficou só com ligar o online e abrir a porta no roteador (o campo de IP saiu).
- Na sala, aparecem só os jogadores reais, sem os nomes dos bots.
- Quem entra numa sala vai para a **tela do evento**, com a lista de jogadores; quem começa a partida é o anfitrião.
- A faixa da sala no alto da tela some sozinha depois de alguns segundos.
- **Não conseguiu jogar pela internet pelo roteador/modem?** Use o **Radmin VPN**: todos entram na mesma rede do Radmin e a sala aparece como se fosse rede local.

### Agradecimentos
- **Noob** e **Daemon**, pelos testes online.

### Correções
- **Desafios** (cartões de jogador) voltam a ser concluídos e liberados: nível, medalhas, vitórias, veículos, classes, personagens, modos, social e Superstar. Os de nível valem na hora, mesmo para o nível já alcançado; medalhas e vitórias contam a partir das próximas corridas. O ranqueado só conta com a opção experimental (em Novidades); a temporada continua indisponível.
- **F11** (captura de defeitos) grava os desenhos de dois quadros seguidos, para investigar as piscadas.
- **Carros invisíveis** na garagem e nas recompensas depois de uma corrida: um item de desenho com dados ruins fazia o resto da lista não ser desenhado.
- **Save copiado** de outra pasta: o launcher passa a usar o perfil copiado em vez de começar um novo.
- Duas causas de fechamento (tela de MVP e durante a corrida) agora são contidas.
- **Preparação de shaders** mais rápida.
- O foco passa para a janela do jogo antes de o launcher minimizar.

## v0.4.2 — times no online, sala mais clara, PlayStation 4 e contenção de falhas

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Online
- **Cartão Online na tela Jogar:** com o modo online ligado no launcher, ele ocupa o lugar do Ranqueado (cujos servidores não existem mais). O anfitrião abre o cartão, espera os amigos e começa a corrida.
- **Escolha de time:** cada jogador troca de equipe com **R3** (clique do analógico direito) ou **F7** nos menus. Antes, todos caíam no time do anfitrião.
- **Nomes reais nas listas de equipes** da tela de configuração da partida, no lugar dos bots.
- **Sala no topo da tela:** número de jogadores e o seu time. Entradas, saídas e trocas de time aparecem como um cartão no canto, sem precisar confirmar.
- **Ping:** durante a corrida, um indicador no canto mostra o sinal.
- **Lista de salas** da rede local na aba **Online**, com jogadores, andamento da corrida e ping.
- **Abrir a porta no roteador** (UPnP, desligado por padrão), para amigos entrarem pela internet. Quem entra na sua sala pela internet vê o seu endereço IP.
- Todos na sala precisam estar na versão 0.4.2 para a escolha de time funcionar.

### Correções
- Falhas que fechavam o jogo ou congelavam a tela **depois de uma corrida** agora são contidas em mais pontos.
- **Primeiro início travando** ([issue #17](https://github.com/defaultdotcfg/rushlauncher/issues/17)): o jogo agora tenta destravar sozinho após 12 segundos parado.
- Quando o Windows reinicia a placa de vídeo, o jogo explica o que houve e fecha, em vez de falhar sem mensagem.
- Os relatórios de erro ficaram menores e mostram a falha que importa.

### Novidades
- **DualShock 4 (PS4) por USB**, lido direto como o DualSense. Ainda não foi testado num controle físico.
- **Discord Rich Presence** mostra tela, modo, pista, veículo e placar.
- **Suporte** no launcher: atalhos para o GitHub, o Discord e o Ko-fi.

### Problemas conhecidos
- **Carros deformados ou sumidos e fechamento depois de algumas corridas** ([#18](https://github.com/defaultdotcfg/rushlauncher/issues/18), [#19](https://github.com/defaultdotcfg/rushlauncher/issues/19)): a causa ainda não foi encontrada.
- **Sombras**, principalmente em placas AMD ([#16](https://github.com/defaultdotcfg/rushlauncher/issues/16)): em investigação.
- **Travamento ao carregar em alguns PCs** ([#21](https://github.com/defaultdotcfg/rushlauncher/issues/21)): ainda sem solução.
- A vibração dos gatilhos continua desligada.

Obrigado a quem testou e enviou relatórios.

## v0.4.1 — correções para placas AMD, volume da playlist e Spotify

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

**No primeiro início depois de atualizar, os shaders são preparados de novo.** Leva alguns minutos; deixe terminar, sem pular.

### Correções
- **AMD, imagem piscando ou psicodélica** com a resolução interna em 1920x1080: corrigido.
- **AMD, travamento da placa de vídeo durante a corrida** (o driver reiniciava): corrigido.
- **Capas das músicas da playlist** apareciam de cabeça para baixo no cartão "Tocando agora".
- A opção de diagnóstico gráfico passa a registrar mais dados quando a placa de vídeo trava, o que ajuda nos relatórios.

### Novidades
- **Volume da playlist igualado ao da trilha do jogo:** cada música sua é abaixada automaticamente para o nível da música original; os arquivos não são alterados. MP3, M4A e FLAC já começam no volume certo. Em OGG e Opus, na primeira vez o volume se ajusta enquanto a música toca. O ajuste só abaixa: uma música mais baixa que a trilha continua como está.
- **Spotify no lugar da música do jogo (experimental):** na aba **Playlist**, ligue **Usar o Spotify**. Abra o app do Spotify neste PC e escolha lá o que ouvir; o jogo toca, pausa e pula a faixa (**L3** ou **F8**) e mostra o cartão com a capa. Não há login no launcher: ele usa os controles de mídia do Windows.
  - Deixe o volume dentro do Spotify em 100%, com "Normalizar volume" ligado. O jogo baixa o volume do Spotify no mixer do Windows e devolve ao pausar e ao sair.
  - O som precisa sair neste PC. Tocando em outro aparelho (Spotify Connect), o jogo controla as faixas, mas não ajusta o volume.
  - Se o jogo fechar com erro, o Spotify pode ficar baixo no mixer: abra o jogo de novo ou ajuste no mixer do Windows.

### Agradecimentos
- Ao **Daemon**, ao **fabioap-cpu** e ao **Radec**, pelos testes em placas AMD e pelos logs que ajudaram a encontrar os problemas maiores.

### Problemas conhecidos
- **Placas AMD:** as correções foram confirmadas por um testador. Problemas de sombras ([issue #16](https://github.com/defaultdotcfg/rushlauncher/issues/16)) continuam em investigação. Se algo ainda piscar ou travar, abra uma [issue](https://github.com/defaultdotcfg/rushlauncher/issues) com o relatório de **Ver log > Gerar relatório**.
- O jogo travando no primeiro início em alguns PCs ([issue #17](https://github.com/defaultdotcfg/rushlauncher/issues/17)) ainda não foi resolvido.
- A vibração dos gatilhos (DualSense e Xbox) continua desligada.

## v0.4.0 — avisos dentro do jogo, conquistas, DualSense e jogar com amigos

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Novidades
- **Cartões desenhados dentro do jogo (novo):** os cartões de conquista e de música agora são desenhados direto na imagem do jogo, antes de ela ir para a tela, em vez de uma janela por cima. Aparecem em qualquer modo (janela, sem bordas, tela cheia), saem em capturas/gravações e não brigam com outros programas. `[Overlay] InGame=0` volta para o modo janela. Posição padrão: canto inferior esquerdo, logo acima dos botões do menu (`[Overlay] Corner` muda).
- **Conquistas do jogo em notificação (novo):** quando o jogo desbloqueia uma conquista, aparece um cartão no canto da tela com o ícone, o nome e a descrição (no idioma do Windows quando o jogo tem a tradução). Cada conquista é avisada uma vez (`ach_seen.txt` ao lado do jogo guarda as já mostradas).
- **Trilha original no cartão "Tocando agora" (novo):** com a música do jogo, o cartão mostra a música licenciada que começa a tocar (artista e título). `[Overlay] GameMusic=0` desliga.
- **Cartão "Tocando agora" (novo):** com a sua playlist ativa, cada música nova mostra no canto da tela um cartão com capa, título, artista e álbum (lidos das tags do arquivo). **L3** (clique do analógico esquerdo) ou **F8** no teclado pula para a próxima música; o cartão mostra a dica "L3 / F8 • próxima" no canto inferior direito. Opções no `onrush.ini`: `[Overlay] Enabled`, `Corner` (TopRight, TopLeft, BottomRight, BottomLeft), `Scale`, `Seconds`; `[Music] SkipWithL3=0` desliga o L3.
- **Jogar com amigos (novo):** a aba **Online** do launcher cria uma sala ou entra na sala de um amigo, de um PC para o outro. Com todos na sala, o anfitrião começa a corrida em **Jogo personalizado** e os outros vão junto.
- A aba mostra as salas abertas na sua rede e o endereço para passar aos amigos. Quem chega no meio de uma corrida entra quando ela acabar.
- **DualSense (PS5) direto por USB:** o jogo lê o controle sem precisar de Steam Input ou DS4Windows. Se o controle já aparece como Xbox (XInput), ele continua sendo usado assim.
- **Vibração do controle:** DualSense e controles Xbox usam a vibração comum (motores), como antes. A vibração dos gatilhos ficou de fora desta versão (a opção foi escondida na aba **Controles**) e volta refinada numa próxima versão.
- **Economia offline e desbloqueios (Perfis):** ao ligar a **Economia offline** de um perfil, o launcher desliga sozinho **Desbloquear tudo** e **Desbloquear cosméticos** (a economia substitui os dois). As **pinturas exclusivas de console** (Xbox e PlayStation) ficam sempre liberadas e a opção saiu do launcher. **Isso não afeta os saves de versões anteriores:** o launcher não altera os saves que você já tinha, e o progresso offline fica em arquivo próprio (`gslocal_state.txt`) na pasta de cada perfil. Quem quiser manter o save antigo intocado pode usar um perfil novo para a economia offline.
- **Ícones dos botões automáticos durante o jogo:** com a opção Automático, os ícones trocam entre Xbox e PlayStation conforme o controle em uso (inclusive ao trocar de controle com o jogo aberto). A opção fixa continua disponível.
- Nova opção **Leitura do controle** na aba Controles (Automático, só XInput ou só HID direto).

### Correções
- **Cache de pipelines:** em placas AMD o jogo mantém a biblioteca de pipelines do próprio jogo e se recupera de carregamentos lentos.
- **Tela branca ao abrir o jogo:** a janela só aparece quando o primeiro quadro está pronto (antes ficava branca por alguns segundos durante o carregamento).

### Agradecimentos
- Ao **fabioap-cpu**, pela contribuição: o relatório de uma Radeon RX 6800 XT (issue #14) ajuda a investigar os problemas gráficos das placas AMD.

### Problemas conhecidos
- **Placas AMD:** em algumas placas AMD ainda aparecem flashes de imagem, gráficos corrompidos ou tela branca durante as corridas, em qualquer versão do driver. A investigação continua.
  - **Quem usa placa AMD: continue mandando os logs!** Em cada versão nova, abra uma [issue](https://github.com/defaultdotcfg/rushlauncher/issues) com o relatório gerado em **Ver log > Gerar relatório** (logs, configurações e capturas F11). Todo log de AMD ajuda a achar a causa.
- A vibração dos gatilhos (DualSense e Xbox) está desligada e escondida; será refinada numa próxima versão.

## v0.3.3 — pinturas de console, ícones de PlayStation e correções

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Novidades
- **Jogo base e atualização:** abaixo das abas, o launcher mostra se achou o jogo base e a atualização final (verde quando achou, vermelho quando falta), com a versão de cada um. O log e o relatório trazem as mesmas duas linhas.
- **Qualidade gráfica de console:** novas opções **PS4**, **Xbox One X** e **PS4 Pro**, com as configurações que o jogo usava em cada console.
- **Ícones de PlayStation:** com um controle de PlayStation ligado, o jogo mostra os botões ✕ ○ □ △ em vez dos de Xbox. Dá para escolher na aba **Controles** do launcher (Automático, Xbox ou PlayStation).
- **Pinturas exclusivas de console:** nova opção na aba **Perfis** libera na garagem as 8 pinturas Blue do PS4 e as 8 Green do Xbox.

### Correções
- Quando o launcher fica numa pasta diferente da pasta do jogo (por exemplo, um zip novo extraído ao lado do antigo), ele agora atualiza os arquivos do port na pasta do jogo antes de abrir.
- Corrigido o jogo fechando nos primeiros minutos em placas de vídeo AMD. Correção feita com a ajuda do Daemon, da equipe do Project Rusher.
- Com o jogo instalado nos discos D:, S: ou T:, os saves, as fotos e o registro voltam a ser gravados (resolve o erro ao salvar).
- O launcher volta a aceitar cópias do jogo que ainda não têm a atualização final e oferece a atualização, em vez de dizer que a pasta não tem o ONRUSH.
- Corrigido o jogo fechando ao entrar no modo foto ou ao trocar a qualidade gráfica.
- Em notebooks com duas placas de vídeo, o jogo agora usa a placa dedicada (resolve a tela branca).

### Agradecimentos
- À equipe do **Project Rusher**: **Daemon**, **Nanza** e **MakaMi3rda**, pela ajuda nesta versão. Um obrigado especial ao Daemon pelos testes que levaram à correção do crash nas placas AMD.

### Problemas conhecidos
- Em algumas placas AMD a tela ainda fica branca durante as corridas. A investigação continua.

## v0.3.2 — diagnóstico gráfico mais completo

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Novidades
- O "Diagnóstico gráfico" também anota no log os valores de luz ambiente e exposição de cada quadro medido, para encontrar a causa da tela branca em algumas placas AMD.

## v0.3.1 — diagnóstico gráfico e relatório de problemas

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Novidades
- Botão "Gerar relatório" na tela de log: junta os logs, as configurações e as últimas capturas (F11) num único arquivo .zip para enviar junto com um problema.
- Opção "Diagnóstico gráfico" nas configurações avançadas: mede a imagem durante a corrida e anota no log em qual etapa do desenho um defeito aparece (por exemplo, tela branca ou pontos pretos). Serve para encontrar problemas que só acontecem em algumas placas de vídeo.

### Correções
- O jogo pode ser capturado com o RenderDoc (ferramenta de depuração gráfica). Antes, ele fechava logo ao abrir. O launcher apaga da pasta do jogo um arquivo do console que não é mais usado e causava isso.

## v0.3.0 — playlist no jogo, DLSS e FSR 3.1/4, mudar usuário

**Como atualizar:** o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Novidades
- **Configurações > Mudar usuário** agora funciona: mostra os perfis do launcher, e o jogo reinicia já no perfil escolhido, com os desbloqueios dele. Um aviso do jogo confirma a troca.
- **Upscaler** com duas opções novas: **NVIDIA DLSS** (placas RTX) e **AMD FSR**, que agora é o FSR 3.1 (ou o FSR 4, nas placas AMD que têm). As duas deixam a imagem bem mais nítida com a resolução interna abaixo de 100%. Se a placa não tiver DLSS, o menu avisa e o jogo usa o FSR.
- **Playlist própria:** as suas músicas, montadas na aba Playlist do launcher, tocam no lugar da trilha do jogo. Elas seguem o jogo: param no carregamento e na pausa e usam o volume da música do jogo.
- Nova página **Configurações > Playlist**, que também aparece nas configurações do menu de pausa. Nela dá para escolher entre a música do jogo e a playlist, tocar em ordem ou aleatória e ligar ou desligar cada música. O launcher guarda essas escolhas.

### Correções
- O jogo não fecha mais ao chegar no menu principal em PCs com programas que desenham por cima do jogo (overlays).

## v0.2.0 — opções gráficas no jogo, FSR 2, mouse e nuvens

**Como atualizar:** não é preciso apagar a pasta do launcher. A partir da v0.1.1, o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual. No primeiro JOGAR depois de atualizar, o launcher refaz parte dos shaders já preparados.

### Novidades
- Novas opções em **Configurações > Gráficos**, dentro do próprio jogo:
  - **Qualidade gráfica:** de Ultra baixa a Ultra, ou Console (o visual original).
  - **Limite de quadros:** de 30 a 240 FPS, ou sem limite.
  - **V-Sync:** ligado ou desligado.
  - **Ajustes detalhados:** resolução interna (50% a 200%), sombras, detalhe do cenário, detalhe dos veículos, tesselação, névoa, efeitos de luz e detritos. Ao escolher uma qualidade gráfica, todos eles mudam para os valores dela, e depois cada um pode ser ajustado à parte. Alguns ajustes só valem a partir da próxima corrida.
  - **Modo de tela, proporção de tela e resolução:** o modo de tela (sem bordas, janela ou tela cheia) muda na hora; a resolução, agora com opções 16:10, 21:9 e 32:9 de verdade, vale a partir da próxima vez que o jogo abrir.
  - As mesmas opções também aparecem em **Configurações no menu de pausa**, no lugar de "Elementos visuais", e podem ser trocadas no meio da corrida.
- As escolhas ficam salvas para a próxima vez, e a opção V-Sync do launcher passou a funcionar.
- Duas câmeras novas na corrida: **capô** e **cockpit** (primeira pessoa). O botão de trocar câmera (RB, ou E no teclado) agora alterna entre distante, próxima, capô e cockpit, e a última escolhida fica salva.
- Nova página **Configurações > Vozes e texto**: o idioma dos textos muda na hora, sem reiniciar. O idioma das vozes também é escolhido ali e vale a partir da próxima vez que o jogo abrir (um aviso do próprio jogo lembra disso ao trocar).
- Nova opção **Upscaler** em Configurações > Gráficos: **TAA** (o original do jogo) ou **FSR 2** (AMD), que deixa a imagem mais nítida quando a resolução interna está abaixo de 100%. Funciona em qualquer placa de vídeo e troca na hora.
- Na corrida, o **mouse gira a câmera** (como o analógico direito); parado por um instante, a câmera volta para trás do carro. Dá para desligar ou ajustar a sensibilidade no `onrush.ini` ([Controls] MouseLook / MouseSensitivity).
- **Mouse nos menus:** passar o mouse sobre uma opção a seleciona, o clique confirma, o botão direito volta e a roda sobe/desce. Nas opções com setas, clicar em ‹ ou › muda o valor. Funciona também no menu de pausa e na escolha de veículo.
- Nova opção **Sair** no menu principal do jogo: fecha o jogo e volta para a área de trabalho, depois de confirmar.
- O jogo abre bem mais rápido: a tela inicial não espera mais pelos servidores online, que não existem mais, e entra direto no modo offline.
- O Discord agora mostra "RushLauncher" e a versão em uso.
- **Launcher com visual novo:** cores grafite mais limpas nos temas escuro e claro, com um fundo simples nas cores do launcher. A lista de perfis também segue as cores do tema.
- As opções gráficas do jogo também estão no launcher, em **Configurações > Gráficos**. O que muda num lugar aparece no outro.
- "Minimizar o launcher ao jogar" agora vem ligado.
- O launcher agora se chama **RushLauncher.exe**. Quem atualiza pelo próprio launcher não precisa fazer nada: o arquivo antigo é trocado sozinho.

### Correções
- Trocar a qualidade gráfica de Console para Ultra com o jogo aberto não fecha mais o jogo.
- Alt+Enter agora alterna corretamente entre tela cheia e janela.
- O log do launcher não cobre mais o menu lateral.
- A resolução escolhida agora é a resolução real do jogo (antes a imagem era sempre 1920×1080 esticada), e telas ultrawide mostram a corrida inteira na largura, sem distorção.
- O launcher ganhou a opção **Proporção de tela**, e a lista de resoluções acompanha a proporção escolhida.
- Iluminação mais fiel ao Xbox: a bruma do céu volta a entrar na luz ambiente, e vários efeitos de céu, névoa e tela que saíam apagados agora aparecem.
- As nuvens voltaram ao céu, e o horizonte ganhou a bruma clara do Xbox.

## v0.1.5 — correção do crash no Windows 10

**Como atualizar:** não é preciso apagar a pasta do launcher. A partir da v0.1.1, o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Port
- O jogo fechava logo no primeiro quadro em versões do Windows diferentes da usada no desenvolvimento (por exemplo, Windows 10 22H2), com crash em `dxgi.dll`. Um diagnóstico antigo do bridge sobrescrevia 14 bytes do `dxgi.dll` num endereço fixo, válido só para um build específico do Windows. Esse hook foi removido.

### Tradutor
- Os pacotes do jogo também trazem ~5600 contêineres de shader sem programa do Xbox, que o jogo nunca usa. O log os mostrava como erro do Python (`AttributeError: 'NoneType' object has no attribute 'find'`), o que parecia uma falha da preparação. Agora eles aparecem como "no Xbox program (not used by the game)".

## v0.1.4 — pasta do jogo ligada a uma cópia movida ou renomeada

**Como atualizar:** não é preciso apagar a pasta do launcher. A partir da v0.1.1, o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual.

### Launcher
- Se a cópia do ONRUSH usada na preparação for movida, renomeada ou apagada, os atalhos `dat` e `EmbeddedXvd` da pasta do jogo ficavam apontando para o nada e o jogo fechava logo ao abrir. Agora o JOGAR percebe isso, mostra onde a cópia estava, pede a pasta nova (aplicando o patch se ela não estiver na 1.80) e liga a pasta do jogo a ela de novo. O diagnóstico do log passou a conferir os pacotes de verdade (`dat\index\dat.ndx`), não só se o atalho existe.

## v0.1.3 — correções na atualização do jogo para a 1.80

**Como atualizar:** não é preciso apagar a pasta do launcher. Na v0.1.1 ou v0.1.2, o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual. Apagar a pasta faria perder o jogo já preparado, os shaders e as configurações.

### Launcher
- Preparar o jogo de novo depois do patch falhava com "copiar SplashScreen.png (erro 32)": o launcher deixava a imagem de fundo aberta enquanto ela aparecia na tela. Agora a imagem é lida para a memória e o arquivo fica livre.
- O `onrush-pc.exe` é recriado sempre que o `game_release_xbox.exe` for mais novo que ele. Antes, se a preparação parasse no meio depois do patch, o `onrush-pc.exe` continuava sendo o jogo antigo e fechava ao abrir.

## v0.1.2 — hotfix da v0.1.1

**Como atualizar:** não é preciso apagar a pasta do launcher. Na v0.1.1 o próprio launcher oferece a atualização. Também dá para descompactar este zip por cima da pasta atual. Apagar a pasta faria perder o jogo já preparado, os shaders e as configurações.

### Launcher
- O JOGAR agora confere a versão do jogo antes de abrir. Uma pasta preparada com uma cópia 1.0.64980.34 (por exemplo, a de uma instalação da v0.1.0 reaproveitada pela v0.1.1) fazia o jogo fechar logo no início. Agora o launcher acha a cópia original pelo atalho `dat`, pede a pasta do patch, atualiza a cópia para a 1.80.100.100 e prepara a pasta do jogo de novo. Se a cópia original não for encontrada, ele pede para escolher a cópia ([#2](https://github.com/defaultdotcfg/rushlauncher/issues/2)).

## v0.1.1 — versão final do jogo, perfis, fotos e correções gráficas

**Atenção:** a partir desta versão o port mira só a versão final do jogo, **1.80.100.100**. Se a sua cópia for a 1.0.64980.34, o launcher pede a pasta do patch de atualização e aplica as diferenças sozinho (os arquivos do patch são movidos para a pasta do jogo, não copiados).

### Launcher
- O projeto agora se chama **rushlauncher**: janela e mensagens com o nome novo, verificação de atualização no repositório `defaultdotcfg/rushlauncher`.
- Novo ícone no launcher e no `onrush-pc.exe` (o `onrush-pc.exe` de instalações antigas é recriado com o ícone no próximo JOGAR).
- Logo maior e centralizado no painel lateral, em todas as abas (Playlist e Fotos mostravam só o texto ou nada).
- **Aba Perfis**: criar, renomear, excluir (vai para a Lixeira) e escolher o perfil salvo. O nome do perfil é o nome do jogador. Dois interruptores por perfil, só em tempo de execução (o save não é alterado):
  - **Desbloquear cosméticos**: libera trajes, manobras, lápides, comemorações, veículos e crashtags do modo online.
  - **Desbloquear tudo (cosméticos e eventos)**: libera também os eventos da carreira.
- **Aba Controles**: troca das teclas que fazem o papel do controle de Xbox no teclado. São duas teclas por ação (acelerar, frear, direção, direcional, botões A/B/X/Y, LB/RB, View, Menu, L3/R3 e analógico direito), com opção de limpar e de voltar ao padrão. O mapeamento fica salvo no `onrush.ini` e vale no próximo JOGAR. Teclas opostas apertadas juntas (esquerda e direita, por exemplo) se anulam, em vez de valer a última.
- O direcional do teclado agora tem teclas próprias (1, 2, 3 e 4). Antes, W, S, A, D e as setas também apertavam o direcional, e acelerar com W abria a lista de provocações na corrida.
- **Tema claro e escuro**: escolha em Configurações → Tema do launcher. A troca é na hora e vale também para a janela de preparo dos shaders.
- **Discord Rich Presence**: o launcher tentava conectar só no instante em que o jogo abria. Agora tenta de novo a cada 15 s enquanto o jogo roda, então funciona com o Discord aberto depois do jogo ou reiniciado no meio. Se o Discord recusar a conexão ou a atividade, o motivo fica no log do launcher.
- **Minimizar o launcher ao jogar** (Configurações): o launcher minimiza quando o jogo abre e volta quando o jogo fecha.
- **Aba Fotos**: galeria das fotos tiradas no jogo (F12), com marcação de várias fotos, Marcar/Desmarcar todas, abrir foto, excluir marcadas (Lixeira) e abrir a pasta.
- A aba Jogar mostra o perfil em uso e as horas de jogo dele, e traz a escolha da pasta do jogo e do patch (a aba Instalação saiu).
- A opção de ir direto ao gameplay saiu.
- Novo visual: o logo **Rush Launcher** substitui o nome na lateral e vira o ícone da janela e do executável.
- A aba Playlist está escondida por enquanto, até a função ser melhor integrada ao jogo.
- **Preparação de shaders em uma etapa, sem abrir o jogo**: o launcher lê os shaders direto dos pacotes do jogo (`dat\`) em vez de abrir o jogo várias vezes para coletá-los. Tradução e compilação acontecem num único passe paralelo, com uma barra de progresso só. Todos os shaders passam a ser compilados com o DXC (o fxc levava até 1 minuto em alguns shaders de computação), então a etapa de "otimizar quando o jogo fecha" deixou de existir.
- Tradutor mais rápido, com o mesmo resultado byte a byte: o DXC roda dentro do processo (antes abria um `dxc.exe` por shader), até 16 processos em paralelo e leitura/padrões em cache no tradutor. Os ~13 mil shaders da versão final passam de 256 s para cerca de 3 minutos (16 threads).

### Jogo
- Porte para a versão 1.80.100.100.
- Corrigido o fechamento do jogo durante o vídeo de introdução quando "pular introdução" está desligado.
- As opções de inicialização do jogo agora chegam a ele (a ponte repassava os argumentos vazios).
- Apertar Alt ou F10 sozinho não congela mais o jogo (abria o menu da janela, que travava a imagem até apertar Esc).

### Gráficos
- Personagens e pilotos voltam a aparecer (cabine, menus, garagem).
- Rosto com a pele "cristal" e árvores como cartões cinza: causa comum no tradutor (uma leitura de constantes lia o endereço já sobrescrito). Tradutor revisão 4: ao subir de versão, o launcher retraduz os shaders sozinho.
- Árvores pretas corrigidas (profundidade dos passes de árvore).
- Telas "Escolha um veículo" e "Jogo pausado" voltam a mostrar o jogo desfocado ao fundo (antes ficavam pretas). Tradutor revisão 6.
- O reflexo de lente (lens flare) do sol não atravessa mais paredes e terreno. Tradutor revisão 5.
- **Sombras do sol**: o passe da máscara de sombra em cascata era traduzido com desvios por lane em vez de por onda de 64 lanes; o terreno distante saía todo em sombra e o chão do menu pré-corrida ficava branco. Agora o mapa inteiro recebe o sol e as sombras de árvores e do carro aparecem. O CS de iluminação principal da corrida usa o mesmo tratamento (cores do ambiente e da areia bem mais próximas do Xbox). Tradutor revisão 9.
- **Névoa e atmosfera**: o passe de névoa volumétrica (froxels) também usava desvios por lane. Com a correção a névoa/bruma volta: o menu pré-corrida ganha montanhas enevoadas, chão azul-claro e céu claro, e a corrida fica com cores de areia e mar bem mais naturais.
- **Partículas da GPU ligadas**: os 22 kernels emissores que ficavam desligados voltam a rodar (a guarda dos despachos indiretos evita o travamento antigo). Efeitos como brilho/aura elétrica azul, destroços e respingos passam a existir. Tradutor revisão 8: o launcher esvazia o `skip.txt` antigo sozinho.
- **Aura do Rush na cor da equipe**: a aura e o respawn dos carros saíam laranja para todo mundo. O tradutor juntava numa só as declarações `t35` (SRV) e `u35` (UAV); a tabela de competidores (registros de 672 bytes) virava um buffer cru lido com passo de 4 a 12 bytes, e os emissores liam equipe, classe do veículo e posição do lugar errado. Agora a aura sai azul na equipe azul e com as cores próprias de cada classe. Tradutor revisão 11.
- **Rastros e franjas ciano**: carros em movimento, poeira e bordas de árvores deixavam rastros ciano/vermelhos. O upscaler temporal lia um valor de vermelho errado da memória compartilhada (uma leitura `ds_read2_b32` cujo registro de endereço é também o primeiro destino usava, na segunda metade, o endereço já sobrescrito). Tradutor revisão 12.
- **Árvores de papelão**: painéis escuros e translúcidos em volta das árvores (os cartões inteiros da folhagem). O passe de G-buffer das árvores não tem teste de alfa e depende de profundidade EQUAL contra o pré-passe para recortar as folhas; um contorno antigo do bridge (da época das árvores pretas) trocava EQUAL por GREATER_EQUAL e deixava o cartão inteiro ser desenhado. Com as posições do pré-passe e do G-buffer agora idênticas, o EQUAL original volta a ser usado.
- **Laços "waterfall" fiéis ao GCN**: o `scc` das operações de máscara de 64 bits e as saídas de laço por `vcc`/`exec` eram calculados por lane. Nos laços que escolhem a textura bindless de cada partícula, cada lane saía assim que a sua textura era lida, e as amostras seguintes ficavam sem os vizinhos do quad (derivadas e mip indefinidos). Agora a wave inteira continua no laço enquanto alguma lane estiver ativa, como no Xbox. Tradutor revisão 13.
- **Respingos de água e poeira apagados**: ao passar pelo rio, o spray quase não aparecia (translúcido, escuro e azulado), e a poeira levantada pelos carros na areia sumia. O compute shader que ilumina as partículas lia as matrizes das cascatas de sombra do sol nos registradores errados: leituras indexadas de constant buffer com 1 a 3 componentes (`tbuffer_load_format_x/xy/xyz idxen`) usavam o tamanho do formato (4/8/12 bytes) como passo do índice, mas os cbuffers são registradores float4, com passo de 16 bytes. Toda partícula dentro das cascatas ficava 100% na sombra. Agora o spray sai branco e opaco como no Xbox, e a poeira e os respingos dos outros carros voltam a aparecer. A mesma leitura existia em cerca de 1.200 outros shaders. Tradutor revisão 14.
- Shaders de captura do céu com desvios estruturados (tradutor revisão 7). O launcher retraduz os shaders sozinho ao subir de revisão.
- 12 dos 13 shaders que o tradutor recusava agora são traduzidos; os desenhos de shaders ainda não traduzidos são ignorados em vez de aparecerem como lixo.

## v0.1.0 — primeira versão pública

Primeira versão do port nativo do **ONRUSH (Xbox One 1.0.64980.34)** para Windows x64 com Direct3D 12. Nenhum arquivo do jogo vem junto: é preciso ter a sua própria cópia do pacote (veja o README).

### O que funciona
- O jogo abre e roda nativamente no PC: tela de título, EULA, menus, tutorial e corridas (testado no Countdown em Big Dune Beach), com controle XInput.
- Tradução em tempo real dos shaders do console (GCN → HLSL), gerados na sua máquina a partir da sua cópia do jogo.
- Cache de pipelines em disco: depois da primeira vez, as pistas carregam sem recompilar shaders.

### Gráficos
- Iluminação completa do G-buffer: sol, normais e relevo das superfícies, pintura dos carros.
- Luz ambiente e reflexos (cubemaps do ambiente e de irradiância).
- Céu e atmosfera pré-calculados: céu com gradiente, areia clara, água azul e sombras azuladas em vez de pretas.
- Árvores e terreno distantes voltam a aparecer (bypass da tesselação), sem buracos no horizonte ao pular rampas.
- Interface: fundo desfocado da EULA, degradês, barra de seleção, efeito VHS na câmera de batida.
- Abertura "PREPARAR / COUNTDOWN" com o carro renderizando.
- Corrigidas faixas pretas no chão, a grade de blocos coloridos em movimento e o "fantasma" verde nas rochas.

### Áudio
- Som do jogo (efeitos, música e vozes) pelo WASAPI.
- **Playlist própria**: toque suas músicas durante o jogo (a música original fica muda), com ordem aleatória e volume.

### Launcher
- **Prepara o jogo sozinho**: ao apertar JOGAR (ou ao escolher a pasta do jogo), basta apontar a sua cópia, ou seja, o pacote extraído com `Mount` e `EmbeddedXvd`. O launcher:
  - copia o executável e os arquivos pequenos (~60 MB) para a pasta dele;
  - liga `dat` e `EmbeddedXvd` como atalhos para a sua cópia;
  - cria o `onrush-pc.exe` (o jogo aparece como ONRUSH™ no Gerenciador de Tarefas).
  A sua cópia não é alterada. Também pela linha de comando: `-setup "<pasta da cópia>"`.
- **Shaders traduzidos sozinhos**, sem Python nem Windows SDK: o tradutor vem junto (`translator\`).
  - Na primeira vez, o JOGAR abre o jogo algumas vezes, em uma janela pequena e sem som, para ele gravar os shaders que usa; o launcher traduz tudo e só então abre o jogo de verdade.
  - Os shaders novos (pistas e menus que você ainda não tinha visitado) são traduzidos quando o jogo fecha, ou no próximo JOGAR.
  - Cerca de 120 shaders de computação levam de 3 s a 1 min cada para compilar. Eles são compilados primeiro no modo rápido, e a primeira preparação cai de mais de 10 minutos para poucos minutos. A versão otimizada é feita quando o jogo fecha, e dá para pular: continua na vez seguinte.
  - Usa no máximo 8 processos de compilação, limitado pela memória livre.
- Resolução, modo de tela (sem bordas, janela ou tela cheia) e VSync.
- Launcher em português, inglês ou espanhol; idioma do texto e da voz do jogo escolhidos separadamente.
- Opção de pular a introdução (tela legal e logos): título em ~2 s.
- Nome do jogador com save próprio e pasta de saves configurável.
- Modo foto: **F12** salva a imagem sem HUD em PNG ou JPG.
- Discord Rich Presence.
- Aba **Playlist**: criar, renomear e excluir playlists; arrastar músicas e pastas; reordenar; pesquisar; ouvir a prévia.
- "Preparando shaders" ao apertar JOGAR, com barra de progresso e botão para pular: tradução, compilação e cache de pipelines.
- Log embutido (ver, copiar, limpar), e o jogo abre sem janela de console.
- Logs enxutos: cada tipo de mensagem repetida aparece só algumas vezes, e cada log guarda só a sessão atual e a anterior (`*.prev.log`).
- **Modo de depuração** (Opções avançadas), desligado por padrão: log completo da bridge e capturas `frame_*.bmp` periódicas da tela.
- Alt+F4 e o botão de fechar da janela fecham o jogo.
- **Atualização automática**: o launcher avisa quando há uma versão nova aqui no GitHub. Se você aceitar, ele baixa o zip, confere o SHA-256, fecha, atualiza a própria pasta e abre de novo. Configurações, saves e shaders são mantidos.

### Estabilidade
- Corrigidos travamentos da GPU por despachos e draws indiretos inválidos (partículas).
- Corrigidos o fechamento ao apertar A na intro, a falha ao carregar o tutorial e travamentos no carregamento e na escolha do veículo.

### Problemas conhecidos
- Fumaça aparece como retângulos com fundo preto, e há placas pretas no chão (inclusive no rastro do rush).
- Blocos pixelados em árvores, água e rochas, e água com reflexo arco-íris em alguns pontos.
- Personagens invisíveis na tela de customização (só aparecem cabelo/contornos).
- Portões verdes do modo Countdown invisíveis (só as setas aparecem).
- Nuvens, poeira na lente (lens dust) e o splash de água dos carros ainda não aparecem.
- Crash ocasional depois do fim de uma corrida.
- Online, multiplayer e cosméticos que dependem do servidor não estão disponíveis.
- Pistas novas podem aparecer com objetos faltando até o jogo ser fechado e os shaders delas serem traduzidos.
