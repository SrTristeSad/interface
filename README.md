# Paint Interface — C++ / Qt

Port independente da camada de interface do [Ibis-Lua](https://github.com/SrTristeSad/Ibis-Lua).
Mantém a identidade azul-tinta/coral e o fluxo de trabalho do projeto Lua, com controles nativos,
barras mais compactas, galeria responsiva e painéis destacáveis. O nome Paint Interface é provisório.

**Escopo:** somente interface gráfica. Não há motor de pintura, edição de pixels, renderização de camadas,
licenciamento ou nuvem. A galeria e os objetos de prévia podem ser salvos localmente em .paintproj;
importação e exportação de imagens compostas são suportadas. Preferências persistem via QSettings.

## Recursos

- Inicio → galeria → tela nova → editor; galeria com pastas aninhadas, seleção, renomeação e movimentação.
- Painel de tela nova à direita: 13 modelos, largura e altura editáveis, sem DPI na criação.
- Editor com as 15 ferramentas da base Lua, 7 ações superiores, dock de 8 ações, espessura e opacidade.
- Pincéis: 12 modelos, pesquisa, prévia sintética e coleções personalizadas persistentes.
- Cor: seletor próprio de cores, RGB/HSV, opacidade, HEX, cor anterior, paleta e histórico.
- Camadas: seleção, visibilidade, pressionar o olho por 500 ms para Solo, restauração, opacidade,
  mesclagem, recorte, bloqueio alfa, bloqueio, renomear, adicionar, excluir e fundo visual.
- Visualização: zoom (roda), rotação (Shift+roda), pan (botão central ou Espaço+arrastar),
  grade, cores/intervalo/origem, guias de quadrinhos e visualização de referência.
- Preferências: barra à esquerda/direita/popup, quantidade de colunas, dicas, roda invertida.
- Painéis flutuantes para seleção, transformação, efeitos, estabilizador, formas, réguas, quadros, tela, texto, materiais e demais ferramentas; parâmetros editáveis, sem processamento. Consulte [a auditoria do editor](AUDITORIA-EDITOR.md) para os limites de paridade.

## Compilar

Requer CMake 3.21+, C++17, Qt 6.5+ (Widgets e Svg). No Windows, utilize MSVC x64 e configure
o caminho da instalação Qt em CMAKE_PREFIX_PATH se não for detectada automaticamente.

```powershell
cmake -S . -B build -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\PaintInterface.exe
```

O workflow de CI foi preparado para gerar um ZIP de execução portátil (inclui as DLLs Qt
e os plugins necessários). Após a execução bem-sucedida, o artefato fica em Actions.

Teste sem Qt, em qualquer compilador C++17:

```sh
g++ -std=c++17 -Isrc tests/model_tests.cpp -o model_tests
./model_tests
```

### Organização

- `src/model.hpp`: modelo de galeria, documento, camadas, dimensões e presets, sem Qt.
- `src/main.cpp`: janelas, widgets, temas, navegação e visualização.
- `assets/icons/`: ícones Lucide reutilizados do Ibis-Lua com licença original.
- `tests/model_tests.cpp`: testes do modelo; `--smoke`: teste de construção de janelas.

## Diferenças e limites

Não é uma cópia visual pixel a pixel do ibisPaint. A referência direta é o código do Ibis-Lua,
com organização revisada, cores próprias, textos em português e widgets redesenhados.
O início oferece criação rápida de tela; não carrega uma classificação/galeria externa.
O desenho do canvas é apenas uma representação da folha. A paridade com todos os 34 estados
de captura do Lua não foi verificada; controles avançados e persistência de obras não estão concluídos.

## Animação quadro a quadro

Na galeria, escolha **Novo → Animação**, um modelo ou tamanho personalizado e 1–60 FPS.
A faixa de animação aparece somente nesse tipo de projeto. Adicione quadros vazios ou duplicados,
importe imagens, arraste para reordenar e abra a configuração de cada quadro para alterar a duração.
O menu de configuração possui três modos de reprodução e onion skin de anteriores, seguintes ou ambos,
com até cinco vizinhos de cada lado, opacidade e cores ajustáveis. O projeto .paintproj mantém os quadros
editáveis, sua duração e as configurações. A galeria salva automaticamente.

A exportação gera PNG animado (APNG) diretamente, sequência PNG com metadados JSON ou MP4
se FFmpeg com libx264 estiver disponível no PATH. O formato MP4 não mantém transparência.
O limite é de 240 quadros, dimensões de até 4096 px / 16 milhões de pixels e 600 ticks por quadro.
O modo usa a composição existente de prévias, imagens importadas, texto e materiais; o motor raster de
pintura, o editor de vídeo com áudio e codecs embutidos ainda não fazem parte desta implementação.
Redimensionamento que altera as dimensões é bloqueado no projeto de animação para preservar todos os quadros.

## Comportamento dos controles

- Um clique na ferramenta de desenho a seleciona; o botão de propriedades da barra inferior
  abre os ajustes correspondentes. Clicar novamente na ferramenta ativa também alterna seus ajustes.
  Transformar, Filtro e Tela abrem a operação imediatamente. Fechar o filtro restaura a ferramenta anterior.
- Clicar no número de um campo inteiro ou decimal abre o teclado numérico flutuante, com teclado físico,
  confirmação, cancelamento por Esc ou clique externo, dígitos, apagar, decimal/sinal conforme o campo
  e avanço para o próximo valor do mesmo painel. Valores confirmados respeitam os limites originais.
- Os deslizadores saltam ao ponto clicado; a espessura oferece maior precisão nos tamanhos pequenos.
  Os botões +/− de ajuste repetem enquanto pressionados. Zoom e rotação mantêm o ponto do cursor fixo.
- As disposições e o tema anteriores permanecem; `--interaction-smoke` verifica os fluxos com eventos reais
  de widgets (além dos testes de modelo, animação e interface já existentes).

### Auditoria de comportamento
[Fluxos corrigidos, cobertura e limitações](AUDITORIA-COMPORTAMENTO.md).
