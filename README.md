<p align="center">
  <img width="300" height="80" alt="RushLauncher" src="https://github.com/user-attachments/assets/60723459-9d94-48f2-b413-8f5a5d927254" />
</p>

<h2 align="center">RushLauncher — Port para PC de ONRUSH™</h2>

<p align="center"><b>Português</b> · <a href="README.en.md">English</a></p>

<p align="center">
  <b>Port não oficial para PC do ONRUSH™ (Xbox One, versão final 1.80.100.100).</b><br>
  Roda o jogo nativamente no Windows x64 com Direct3D 12, a partir da sua própria cópia.
</p>

<p align="center">
  <a href="https://github.com/defaultdotcfg/rushlauncher/releases/latest">Download</a> ·
  <a href="#início-rápido">Início rápido</a> ·
  <a href="CHANGELOG.md">Novidades</a> ·
  <a href="https://github.com/defaultdotcfg/rushlauncher/issues">Reportar um bug</a>
</p>

![Corrida no ONRUSH rodando no PC](docs/images/race.jpg)

> [!IMPORTANT]
> O RushLauncher **não contém nenhum arquivo do jogo**. Para jogar, você precisa da **sua própria cópia** do pacote do jogo. Os shaders são lidos e traduzidos na sua máquina, a partir dessa cópia.

> [!NOTE]
> Este é um **projeto de hobby**, feito no meu tempo livre, **sem manutenção ativa** e **sem cronograma de atualizações**: novas versões saem quando (e se) houver tempo. Pull requests são bem-vindos, mas **provavelmente não serão revisados**.

**Conteúdo:** [O que é](#o-que-é-o-rushlauncher) · [Destaques](#destaques) · [No jogo](#no-jogo) · [O launcher](#o-launcher) · [Download](#download) · [Início rápido](#início-rápido) · [Controles](#controles) · [Configurações](#configurações) · [Dicas](#dicas) · [Perguntas frequentes](#perguntas-frequentes-e-problemas) · [Próximos passos](#próximos-passos) · [Para desenvolvedores](#para-desenvolvedores) · [Apoie o projeto](#apoie-o-projeto) · [Créditos](#créditos) · [Licença](#licença) · [Aviso legal](#aviso-legal)

## O que é o RushLauncher?

RushLauncher roda o executável de Xbox One do jogo direto no Windows, sem emulador. Ele substitui as bibliotecas do sistema do console por versões próprias e traduz para o Direct3D 12 do PC as chamadas gráficas e os shaders da GPU do Xbox (GCN).

O launcher cuida de tudo: prepara o jogo a partir da sua cópia, aplica o patch da versão final, traduz os shaders e abre o jogo. Veja [Como funciona](#como-funciona).

## Destaques

- **Nativo no Windows.** O código do jogo roda direto na CPU. Os gráficos usam Direct3D 12.
- **Preparação automática.** Os shaders são lidos dos pacotes do jogo, traduzidos e compilados uma vez, com barra de progresso. Os pacotes grandes (`dat\`, ~34 GB) não são duplicados, e quem tem a versão 1.0.64980.34 recebe o patch 1.80.100.100.
- **Opções gráficas de PC.** Qualidades de Ultra baixa a Ultra e as de console, limite de quadros de 30 a 240 FPS, proporções 16:10, 21:9 e 32:9, FSR 3.1/4 e NVIDIA DLSS.
- **Controle, teclado e mouse.** Controles de Xbox, DualSense e DualShock 4 (USB), teclado configurável e mouse nos menus e na câmera.
- **Jogar com amigos.** Salas de um PC para o outro, pela rede local ou pela internet.
- **Sua música.** Playlist própria ou Spotify (experimental) no lugar da trilha do jogo.
- **Cartões na tela** para conquistas e para a música que começa a tocar.
- **Perfis**, cada um com o próprio save, e economia offline (experimental).
- **Modo foto** (**F12**) com galeria no launcher, **atualização automática**, Discord Rich Presence e launcher em português, inglês e espanhol.

## No jogo

<p>
  <img src="docs/images/race-rush.jpg" width="49%" alt="Rush ativado numa pista de terra">
  <img src="docs/images/race-water.jpg" width="49%" alt="Buggy atravessando a água na praia">
</p>
<p>
  <img src="docs/images/race-loop.jpg" width="49%" alt="Carro saindo de um túnel de metal">
  <img src="docs/images/race-beach.jpg" width="49%" alt="Moto na praia com outros pilotos à frente">
</p>

![Menu principal do jogo](docs/images/menu.jpg)

### Opções gráficas

**Configurações > Gráficos**, no próprio jogo e no menu de pausa:

- **Qualidade gráfica:** de Ultra baixa a Ultra, ou as configurações dos consoles (Xbox One, Xbox One X, PS4 e PS4 Pro).
- **Upscaler:** TAA (o original), AMD FSR 3.1 / FSR 4 ou NVIDIA DLSS (placas RTX).
- **Tela:** sem bordas, janela ou tela cheia; 16:9, 16:10, 21:9 e 32:9; V-Sync e limite de quadros.
- **Ajustes detalhados:** resolução interna, sombras, cenário, veículos, tesselação, névoa, efeitos de luz e detritos.

![Opções gráficas dentro do jogo](docs/images/ingame-graphics.jpg)

O jogo também ganhou as câmeras de **capô** e **cockpit**, as páginas **Vozes e texto**, **Playlist** e **Mudar usuário** nas configurações e a opção **Sair** no menu principal.

### Música e cartões na tela

- Um cartão mostra a música que começa a tocar, seja da trilha licenciada, da sua playlist ou do Spotify. As conquistas desbloqueadas aparecem do mesmo jeito.
- **Playlist própria:** monte na aba **Playlist**. As músicas tocam no volume da trilha do jogo e param no carregamento e na pausa.
- **Spotify (experimental):** ligue **Usar o Spotify** e deixe o app aberto neste PC. O jogo toca, pausa e pula as faixas, sem login no launcher.
- **L3** (clique do analógico esquerdo) ou **F8** pula para a próxima música.

![Cartão "Tocando agora" com uma música da trilha](docs/images/now-playing.jpg)

### Jogar com amigos

> **Aviso:** o online é um recurso **experimental**, e hospedar a partida direto pelo roteador pode ser instável: cada provedor e cada país tem restrições próprias de porta. Para a maioria dos jogadores, o mais fácil é o **Radmin VPN** (gratuito, sem limite de jogadores): todos entram na mesma rede do Radmin e a sala aparece como rede local. Conectado ao Radmin, **não precisa ligar "Abrir a porta no roteador"**; essa opção é só para quem hospeda sozinho e sabe que o provedor não bloqueia nada. Podem acontecer travamentos e desconexões enquanto os problemas são corrigidos um por um.

Na aba **Online** do launcher, ligue **Jogar online**. No jogo, o cartão **Jogo rápido** da tela Jogar cria uma sala ou entra em uma da sua rede; o anfitrião espera os amigos e começa a corrida. Pela internet, o anfitrião escolhe **Copiar meu IP** no menu da sala e envia aos amigos, que o copiam e escolhem **Entrar pelo IP copiado** no menu do Jogo rápido (a porta UDP 1337 do anfitrião precisa estar aberta). Cada jogador escolhe o time com **R3** ou **F7**.

Pela internet, o roteador do anfitrião precisa liberar a porta **UDP 1337**: marque **Abrir a porta no roteador** (UPnP) ou libere por lá. Se a sala não funcionar pelo roteador/modem, use o **Radmin VPN** (ou outra rede virtual, como ZeroTier): todos entram na mesma rede e a sala aparece como se fosse local. A conexão é direta entre os PCs, então os jogadores podem ver o endereço IP uns dos outros.

## O launcher

<p>
  <img src="docs/images/launcher-settings.png" width="49%" alt="Aba Configurações, com as opções gráficas">
  <img src="docs/images/launcher-playlist.png" width="49%" alt="Aba Playlist">
</p>
<p>
  <img src="docs/images/launcher-controls.png" width="49%" alt="Aba Controles">
  <img src="docs/images/launcher-profiles.png" width="49%" alt="Aba Perfis">
</p>

Ele também mostra se achou o jogo base e a atualização final, e em **Ver log > Gerar relatório** junta os logs, as configurações e as capturas num `.zip` para reportar um problema.

## Download

| Plataforma | Como obter | Testado em |
|---|---|---|
| Windows 10/11 x64 | Zip `rushlauncher-vX.Y.Z.zip` da [última release](https://github.com/defaultdotcfg/rushlauncher/releases/latest) | Windows 11, Ryzen 7 5700, RTX 3060 12 GB |

Para conferir o zip baixado, compare o SHA-256 com o que aparece ao lado do arquivo na página da release:

```powershell
Get-FileHash .\rushlauncher-vX.Y.Z.zip -Algorithm SHA256
```

O que mudou em cada versão está no [CHANGELOG](CHANGELOG.md).

### Requisitos do sistema

- Windows 10 ou 11, 64 bits.
- GPU com Direct3D 12 (feature level 12_0) e driver atualizado.
- A sua cópia do jogo: o pacote extraído do ONRUSH para Xbox One (a pasta com `Mount\` e `EmbeddedXvd\`). Se ela for a versão 1.0.64980.34, também a pasta do patch da versão 1.80.100.100.
- Espaço: ~36 GB para o jogo preparado com o patch e shaders traduzidos.

## Início rápido

1. Extraia o zip em qualquer pasta.
2. Abra o `RushLauncher.exe` e escolha a pasta da sua cópia do jogo (o pacote extraído, com `Mount\` e `EmbeddedXvd\`).
3. Se a cópia não estiver na versão final, o launcher pede a pasta do patch 1.80.100.100 e aplica as diferenças. Os pacotes novos são **movidos** da pasta do patch para a cópia: no mesmo disco, isso é instantâneo e não ocupa espaço extra.
4. O launcher prepara o jogo na própria pasta: copia o executável e os arquivos pequenos (~60 MB), liga `dat\` e `EmbeddedXvd\` à sua cópia por atalhos (junctions) e cria o `onrush-pc.exe`. A sua cópia não é alterada.
5. Aperte **JOGAR**. Na primeira vez aparece **Preparando shaders**: o launcher lê os shaders dos pacotes do jogo, traduz e compila tudo, e só então abre o jogo. Leva alguns minutos e acontece uma vez só. Ela só se repete se os pacotes do jogo mudarem ou se uma versão nova do tradutor precisar.
6. O botão **Pular** abre o jogo na hora. O que faltou é feito no próximo JOGAR.

Pela linha de comando, `RushLauncher.exe -setup "D:\caminho\do\pacote"` prepara o jogo sem passar pela interface.

### Como atualizar

O launcher procura novas versões ao abrir (e no botão **Verificar atualizações**). Se você aceitar, ele baixa o zip, confere o SHA-256, fecha, instala e abre de novo. Configurações, perfis, saves, fotos, shaders e os arquivos do jogo são mantidos. Para atualizar à mão, extraia o zip novo por cima da pasta antiga.

## Controles

- **Xbox (XInput):** funciona direto.
- **DualShock 4 (PS4) por USB:** lido do mesmo jeito que o DualSense (ainda não testado num controle físico).
- **DualSense (PS5) por USB:** o jogo lê o controle sem Steam Input nem DS4Windows e mostra os botões ✕ ○ □ △. Na aba **Controles** dá para fixar os ícones (Xbox ou PlayStation) e escolher como o controle é lido.
- **Mouse:** nos menus, passar por cima seleciona, o clique confirma, o botão direito volta e a roda sobe e desce. Na corrida, ele gira a câmera.
- **Teclado:** funciona como um controle de Xbox, ao mesmo tempo que o controle de verdade, e só é lido enquanto a janela do jogo está em foco.

### Mapeamento padrão do teclado

| Ação no jogo | Botão do controle | Tecla 1 | Tecla 2 |
|---|---|---|---|
| Acelerar | RT | W | ↑ |
| Frear e ré | LT | S | ↓ |
| Esquerda / direita | Analógico esquerdo | A / D | ← / → |
| Cima / baixo (menus) | Analógico esquerdo | W / S | ↑ / ↓ |
| Provocações | Direcional ↑ / ↓ / ← / → | 1 / 2 / 3 / 4 | — |
| Confirmar | A | Enter | Espaço |
| Voltar | B | Esc | Backspace |
| — | X | X | — |
| — | Y | Y | — |
| Trocar câmera (RB) | LB / RB | Q / E | — |
| — | View | Tab | — |
| Pausa | Menu | F1 | — |
| — | L3 / R3 (clique dos analógicos) | sem tecla | — |
| — | Analógico direito (← → ↑ ↓) | J / L / I / K | — |

W e S aparecem duas vezes de propósito: a mesma tecla acelera (ou freia) na corrida e anda pelos menus. O direcional tem teclas próprias porque, na corrida, ele abre a lista de provocações.

### Trocando as teclas

Na aba **Controles** do launcher:

1. Escolha a ação na lista.
2. Clique em **Trocar tecla 1** ou **Trocar tecla 2** (ou dê dois cliques na linha) e aperte a tecla nova. Clique em **Cancelar** para desistir.
3. **Limpar as teclas da ação** deixa a ação sem tecla. **Restaurar o padrão** volta tudo para a tabela acima.

Cada ação aceita duas teclas, e uma tecla pode servir para mais de uma ação. As mudanças são salvas na hora (`onrush.ini`, seção `[Keyboard]`) e valem a partir do próximo **JOGAR**. F11 e F12 não podem ser usadas, porque são atalhos do jogo.

### Atalhos

| Atalho | Ação |
|---|---|
| **F8** ou **L3** | Próxima música (playlist ou Spotify) |
| **F7** ou **R3** | Trocar de time na sala online |
| **F12** | Foto sem interface (pasta `fotos\`) |
| **F11** | Salva os próximos 12 quadros como BMP na pasta `capturas` (útil para reportar falhas de imagem; apague pelo launcher em **Ver log** › **Apagar capturas**) |
| **Alt+Enter** | Alterna entre janela e tela cheia sem bordas |
| **Alt+F4** | Fecha o jogo |

## Configurações

<details>
<summary>Opções do launcher (aba <b>Configurações</b>)</summary>

| Opção | Escolhas | Padrão |
|---|---|---|
| Modo de tela | Sem bordas, Janela, Tela cheia | Sem bordas |
| Proporção de tela e resolução | 16:9, 16:10, 21:9 ou 32:9, com as resoluções de cada uma | 1920 × 1080 |
| Sincronização vertical (VSync) | Ligada ou desligada | Ligada |
| Idioma do texto | Automático (sistema) ou um idioma do jogo | Automático |
| Idioma da voz | Igual ao texto ou um idioma do jogo | Igual ao texto |
| Pular introdução | Pula a tela legal e os logos | Desligado |
| Fotos do modo foto (F12) | PNG (maior qualidade) ou JPG (mais leve) | PNG |
| Discord Rich Presence | Mostra que você está jogando ONRUSH | Ligado |
| Pasta do jogo / Pasta de saves | Qualquer pasta | Pasta do launcher |
| Idioma do launcher | Português, English, Español | Português |
| Tema do launcher | Escuro ou Claro (muda na hora) | Escuro |
| Minimizar o launcher ao jogar | O launcher minimiza quando o jogo abre e volta quando ele fecha | Ligado |

As opções de **Gráficos** (as mesmas de dentro do jogo) ficam na mesma aba: o que muda num lugar aparece no outro.

| Opção avançada | Para que serve |
|---|---|
| Camada de depuração do Direct3D 12 | Diagnóstico de erros gráficos (deixa o jogo mais lento) |
| Modo de depuração | Log completo e capturas BMP de quadros, para reportar problemas |
| Diagnóstico gráfico | Anota no log em qual etapa do desenho um defeito aparece |

</details>

<details>
<summary>Perfis (aba <b>Perfis</b>)</summary>

A aba cria, renomeia e exclui perfis (o nome do perfil é o nome do jogador). Cada perfil tem o próprio save e as próprias horas de jogo, e também:

- **Desbloquear cosméticos** e **Desbloquear tudo (cosméticos e eventos)**, aplicados só enquanto o jogo roda (o save não é alterado).
- **Economia offline (experimental):** substitui os dois desbloqueios; os itens ganhos ficam no perfil. Não altera os saves de versões anteriores.

As pinturas exclusivas de console (Xbox e PlayStation) ficam sempre liberadas.

</details>

## Dicas

- Deixe a primeira preparação de shaders terminar. Com **Pular**, o jogo abre antes, mas pode faltar parte da imagem até o próximo JOGAR.
- Guarde a sua cópia do jogo no mesmo disco do launcher: os atalhos e o patch ficam instantâneos.
- Depois de atualizar o driver de vídeo, o primeiro JOGAR remonta o cache de pipelines (alguns segundos).
- A tela cheia sem bordas é a mais estável. Use **Alt+Enter** para trocar sem fechar o jogo.
- Com o Spotify, deixe o volume dentro dele em 100% e "Normalizar volume" ligado.

## Perguntas frequentes e problemas

**O jogo não vem junto?** Não. Você precisa da sua própria cópia do pacote de Xbox One. O projeto não distribui nada do jogo.

**Funciona com a versão 1.0.64980.34?** Funciona depois do patch 1.80.100.100, que o launcher aplica sozinho se você indicar a pasta do patch.

**A preparação de shaders vai rodar toda vez?** Não. Ela roda na primeira vez, quando os pacotes do jogo mudam ou quando uma versão nova do launcher traz um tradutor corrigido.

**Placa de vídeo AMD: flashes, imagem corrompida ou travamento.** A v0.4.1 corrige a imagem piscando em 1920x1080 e o travamento da placa durante a corrida; atualize e deixe a preparação dos shaders terminar. Problemas de sombras continuam em investigação. Se algo ainda acontecer, abra uma [issue](https://github.com/defaultdotcfg/rushlauncher/issues) com o relatório de **Ver log > Gerar relatório**.

**Partes da imagem estão erradas ou faltando.** Alguns efeitos ainda não são traduzidos corretamente (veja [Próximos passos](#próximos-passos)). Reporte com uma captura: **F11** salva 12 quadros seguidos.

| O quê | Onde fica (pasta do launcher) |
|---|---|
| Log do launcher | `onrush_launcher.log` |
| Log do jogo e da ponte gráfica | `onrush_d3d12_x.log` (a sessão anterior fica em `*.prev.log`) |
| Configurações | `onrush.ini` |
| Saves | `save\<jogador>\` (ou a pasta de saves escolhida) |
| Fotos | `fotos\` |
| Shaders traduzidos | `shaders\translated\` |

### Reportando um bug

1. Ligue o **Modo de depuração** nas opções avançadas e reproduza o problema.
2. Se for um problema de imagem, aperte **F11** na hora.
3. Clique em **Ver log > Gerar relatório** e abra uma [issue](https://github.com/defaultdotcfg/rushlauncher/issues) com o `.zip` gerado, o que aconteceu e o modelo da sua GPU.

## Próximos passos

- Corrigir os efeitos visuais que ainda faltam ou aparecem errados, como as sombras em placas AMD ([issue #16](https://github.com/defaultdotcfg/rushlauncher/issues/16)).
- Resolver o travamento no primeiro início em alguns PCs ([issue #17](https://github.com/defaultdotcfg/rushlauncher/issues/17)).
- Trazer de volta a vibração dos gatilhos (DualSense e Xbox).
- Otimizar o desempenho e a preparação de shaders.

Sem datas: as versões saem quando estiverem prontas.

## Para desenvolvedores

### Como funciona

| Pasta | Conteúdo |
|---|---|
| `src/launcher` | `RushLauncher.exe`: prepara o jogo, aplica o patch, extrai e traduz os shaders, perfis, fotos, configurações, Discord e atualização automática |
| `src/d3d12_x` | Ponte D3D12.X (Xbox) → D3D12 de PC: PSOs, descritores, tradução de shaders, ESRAM, modo foto, música, cartões na tela e jogo em rede |
| `src/kernelx`, `src/combase`, `src/EtwPlus`, `src/MMDevAPI` | Substitutos das bibliotecas do sistema do console |
| `scripts/translator` | Tradutor GCN → HLSL (`gcn2hlsl.py`), bypass de tesselação e compilação com o DXC; `translate_all.py` é o ponto de entrada |
| `scripts/build_translator.ps1` | Empacota o tradutor como `translator\olauncher-translator.exe` (PyInstaller) com o DXC do Windows SDK |
| `scripts/build.ps1` | Compila tudo em `bin\` |
| `scripts/fetch_upscalers.ps1` | Baixa (versão fixa, conferida por hash) os arquivos do AMD FidelityFX SDK (FSR 3.1/4) e do NVIDIA DLSS SDK em `deps\upscalers\`; o `build.ps1` chama sozinho |
| `src/rl_dlss` | `rl_dlss.dll`: o DLSS fica num módulo à parte, porque o SDK da NVIDIA não é livre (ver `THIRD_PARTY.md`) |
| `scripts/stage.ps1` | Monta a pasta jogável juntando a sua cópia do jogo com os binários |
| `tools/onrush_viewer` | [OnRush Viewer](tools/onrush_viewer/README.md): vê os veículos direto dos arquivos do jogo, troca peças e pinturas |

A preparação de shaders tem três partes:
1. **Extração.** O launcher lê os pacotes `dat\*.dat` (fluxos LZ4) e grava cada shader (VS, PS, CS e pares de tesselação) em `shaders\`, com o mesmo nome que a ponte usa.
2. **Tradução.** O tradutor converte o microcódigo GCN de cada shader em HLSL e compila para DXIL com o DXC, em paralelo.
3. **Pipelines.** O launcher monta o cache de pipelines da sua GPU.

### Compilando

Requisitos: Visual Studio 2022 ou mais novo, com **Desenvolvimento para desktop com C++**; Windows SDK 10.0.22621 ou mais novo; e, para empacotar o tradutor, **Python 3.10+** com `pyinstaller`.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1             # gera bin\
powershell -ExecutionPolicy Bypass -File scripts\build_translator.ps1  # gera bin\translator\ (Python + pyinstaller)
# opcional, sem o launcher: monta dist_game\ a partir da sua cópia
powershell -ExecutionPolicy Bypass -File scripts\stage.ps1 -GameRoot "D:\caminho\do\pacote"
```

Para traduzir os shaders sem o launcher (com Python e o Windows SDK): `python scripts\translator\translate_all.py <pasta do jogo>`.

### Variáveis de diagnóstico

| Variável | Efeito |
|---|---|
| `ONRUSH_SKIP_INTRO=1` | Pula a tela legal e os logos |
| `ONRUSH_NO_AUDIO=1` | Roda sem áudio |
| `ONRUSH_VERBOSE_LOG=1` | Log completo (sem limite de linhas por mensagem) |
| `ONRUSH_FRAME_DUMPS=1` | Capturas periódicas `frame_*_backbuffer.bmp` |
| `ONRUSH_NO_TESS_BYPASS=1` | Desliga o bypass de tesselação |
| `ONRUSH_SKIP_DRAW_PS=h1,h2` | Pula draws pelo hash do PS/VS |
| `HLSLC_DXC_EXE=1` | O tradutor usa o `dxc.exe` em vez do DXC dentro do processo |

## Apoie o projeto

O RushLauncher é gratuito e vai continuar sendo. Se quiser ajudar no desenvolvimento:

<a href="https://ko-fi.com/F5F12BF674"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Apoiar no Ko-fi"></a>

## Créditos

| Projeto | Para que é usado | Licença |
|---|---|---|
| [WinDurango](https://github.com/WinDurango/WinDurango) | Base de `src/d3d12_x` e `src/MMDevAPI` | LGPL-3.0 |
| SlimEra (XWine1) | Base de `src/kernelx`, `src/combase` e `src/EtwPlus` | MIT |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | Compila os shaders traduzidos (vai no zip, em `translator\`) | NCSA + MIT; `dxil.dll` sob a licença da Microsoft que acompanha o DXC |
| [Python](https://www.python.org) e [PyInstaller](https://pyinstaller.org) | Executam o tradutor empacotado | PSF; bootloader GPL com exceção |

Obrigado ao **Daemon**, ao **fabioap-cpu** e ao **Radec** pelos testes em placas AMD e pelos logs que ajudaram a encontrar os problemas. Obrigado também à equipe do **Project Rusher** (**Daemon**, **Nanza** e **MakaMi3rda**).

Os textos das licenças estão em `licenses\` e, no zip, em `translator\licenses\`. Detalhes em [THIRD_PARTY.md](THIRD_PARTY.md).

## Licença

Distribuído sob a **GPL-3.0** (`LICENSE`), compatível com o código de terceiros acima.

## Aviso legal

ONRUSH é marca registrada da Codemasters e da Electronic Arts. Xbox e Direct3D são marcas da Microsoft. Este projeto não é afiliado, patrocinado nem endossado por nenhuma delas. Nenhum arquivo do jogo ou do software do sistema do Xbox One está incluído: o código-fonte contém só o necessário para interoperar com eles (layouts de funções e estruturas, mapeamentos e hashes de shaders). As capturas de tela mostram o jogo, cujos direitos são dos seus donos.

## Notas

O port está sendo desenvolvido e testado com:

- Ryzen 7 5700
- NVIDIA RTX 3060 (12 GB)
- 40 GB de RAM (DDR4)

Espere melhores otimizações e ajustes na compilação de shaders nas próximas versões.
