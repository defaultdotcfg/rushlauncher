# OnRush Viewer (visualizador de modelos)

Ferramenta local para ver e editar os veículos do OnRush direto dos arquivos do jogo
(`dat/`). Nada é extraído para o disco. Só são gravados os arquivos que você pede:
mods em `<jogo>/mods/` e exportações em `<jogo>/exports/`.

> **Não distribua** modelos ou texturas exportados. Eles são do jogo. Mods de vehicledef (JSON)
> são só configuração e podem ser compartilhados.

## Como abrir

**Pelo exe:** dê dois cliques em `OnRushViewer.exe`. Ele acha a pasta do jogo sozinho se estiver
dentro dela (ou na pasta acima). Se não achar, pergunta uma vez e lembra a escolha em
`%APPDATA%\OnRushViewer\config.json`. O navegador abre sozinho. Feche a janela preta para encerrar.
Se o visualizador já estiver aberto, o exe só abre o navegador de novo.

Para gerar o exe (precisa de `pip install pyinstaller numpy pillow`):

```
python tools/onrush_viewer/build_exe.py      ->  tools/onrush_viewer/dist/OnRushViewer.exe
```

O exe tem só o código do visualizador e a interface, nada do jogo.

**Várias versões do jogo:** o menu **Versão** no topo troca entre as pastas conhecidas, e
"+ Adicionar pasta…" inclui outra. O tipo de cada pasta é detectado sozinho:

| pasta | detectada como | mods |
|---|---|---|
| pasta do port (tem `d3d12_x.dll`) | Xbox (port) | sim, em `<jogo>/mods` |
| pacote Xbox (`Mount\dat`) | Xbox | não, só leitura |
| dump de PS4 (`data\dat`, `eboot.bin`) | PS4 | não, só leitura |
| qualquer outra pasta com `dat.ndx` | Outra versão | não, só leitura |

- **Patch de PS4 (ex.: `CUSA09559-5.00`):** os pacotes que faltam são procurados na pasta irmã do jogo base (`CUSA09559-1.00`).
- **Exportações:** nas versões só de leitura vão para `Documentos\OnRushViewer\exports\<versão>`. Nada é gravado dentro dos dumps.
- **Pela linha de comando:** use `--game` várias vezes.

**Pelo Python:**

```
python olauncher/tools/onrush_viewer/server.py --game <pasta do jogo> --open
```

A interface abre em `http://127.0.0.1:8765/`. O servidor só escuta no próprio PC.
Requisitos: Python 3.10+, `numpy` e `Pillow`. A página carrega o three.js do jsdelivr,
então precisa de internet.

## O que faz

- **Veículos**: lista os 605 presets (`vehicledefs/*.json`) com filtro e tipo (carro, moto, buggy,
  caminhão). O veículo é montado como no jogo: chassi + peças trocáveis (`swaps`) no nó certo da
  hierarquia.
- **Peças**: troca carroceria, rodas, garrafas de boost, barras, braço oscilante, farol etc.
  O menu só mostra as variações que existem.
- **Pintura**: os 4 slots de cada grupo (carroceria, chassi, rodas, barras…) com as 189 pinturas
  do jogo (`art:materials/car_paints`). A livery do preset (decalques com alfa) fica por cima da cor 1.
- **Salvar como mod**: grava `mods/art/models/vehicles/vehicledefs/<preset>.json`, que o launcher
  empacota. **Restaurar original** apaga esse arquivo.
- **Exportar OBJ**: grava `.obj` + `.mtl` + texturas PNG em `<jogo>/exports/<nome>/`. A livery já
  sai aplicada sobre a pintura. Abre no Blender (Z espelhado para o sistema destro).
- **Arquivos**: navega e busca em todo o `dat`. Abre `.gso` em 3D, `.gtx`/`.gmp` como imagem
  (BC1/BC5/BC7, usando o maior tier) e JSON/cfg/texto.
- LOD 0–3, wireframe, girar, captura PNG.

## Limites conhecidos

- Os materiais são uma **aproximação**. O shader real mistura Paint1/Paint2/Livery/Anodised com
  máscaras (`metal_parts_m`) e cores de vértice. O visualizador usa só a cor 1 de cada grupo.
- Texturas não comprimidas (formatos 6, 7 e 30) ainda não abrem.
- Livery nova (importar imagem) ainda não existe: precisa de um codificador BC7 e um gravador de `.gtx`.
- O Scene Viewer do exe (`-script`) é um visualizador de **fases**, não foi testado.

## Arquivos

| arquivo | o que é |
|---|---|
| `server.py` | servidor HTTP + leitura do `dat` (com override de `mods/`) + export |
| `ovmodel.py` | `.gso` → malhas (numpy), materiais, hierarquia, montagem de veículo |
| `ovtex.py` | `.gtx`/`.gmp` → DDS/PNG |
| `static/` | interface (three.js) |
| `../../scripts/gso_tool.py` | leitor de `.gso` em linha de comando (info / obj) |

Formato `.gso` resumido em `scripts/gso_tool.py`. Pontos-chave:
- O espaço da engine é canhoto (D3D, face da frente horária). Espelhar Z basta, sem inverter a ordem dos índices.
- As malhas ficam no espaço local do nó. As peças `_swpNN` se prendem ao nó de mesmo nome do `<veículo>.gso`.
  Se o nó não existir, valem o plural/singular ou o nó principal da peça.
- A UV0 da carroceria (`body_paint`) é a UV da livery: o lado esquerdo e o direito ficam em metades diferentes da textura.
- A lataria de fora é `body_paint`. `body_fibre` é a face interna.
