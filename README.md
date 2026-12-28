# Paint Interface — C++ / Qt

Port independente da camada de interface do [Ibis-Lua](https://github.com/SrTristeSad/Ibis-Lua).
Mantém a identidade azul-tinta/coral e o fluxo de trabalho do projeto Lua, com controles nativos,
barras mais compactas, galeria responsiva e painéis destacáveis. O nome Paint Interface é provisório.

**Escopo:** somente interface gráfica. Não há motor de pintura, edição de pixels, renderização de camadas,
licenciamento, nuvem, importação ou exportação de imagens. A galeria e as propriedades dos documentos
são simuladas em memória; as preferências da interface persistem via QSettings.

## Recursos

- Inicio → galeria → tela nova → editor; galeria com pastas aninhadas, seleção, renomeação e movimentação.
- Painel de tela nova à direita: 13 modelos, largura/altura editáveis e DPI nos formatos de papel.
- Editor com as 15 ferramentas da base Lua, 7 ações superiores, dock de 8 ações, espessura e opacidade.
- Pincéis: 12 modelos, pesquisa e prévia sintética; coleções não implementadas indicadas como indisponíveis.
- Cor: seletor Qt embutido, RGB/HSV/alpha conforme o seletor, HEX, cor anterior e paleta.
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
