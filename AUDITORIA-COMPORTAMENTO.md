# Auditoria de comportamento — interface C++ (Windows)

## Escopo
Comparação do fluxo de interação com o manual público do ibisPaint (Windows), sem reproduzir seu desenho de interface. A aparência azul translúcida, organização das barras, ícones, controles de tamanho/opacidade, galeria e painéis previamente aprovados foram mantidos. Não é uma certificação de paridade: não houve execução lado a lado do programa proprietário nem teste físico de mesa digitalizadora. O projeto ainda é a camada de interface com prévias editáveis, não o motor raster definitivo.

Referências de comportamento: [manual oficial](https://ibispaint.com/lecture/index.jsp), capítulos de atalhos de teclado e mouse (Windows), uso/adição de camadas, camada de seleção, galeria, ferramentas e animação. 

## Divergências corrigidas

| Área | Antes | Comportamento nesta revisão |
|---|---|---|
| Navegação da tela | Só arrasto com Espaço, botão do meio e roda | Z ou Alt+Espaço e arrasto para zoom ancorado; R ou Shift+Espaço e arrasto circular para rotação; Alt+Ctrl e arrasto para espessura. Soltar ou perder foco encerra o gesto. |
| Atalhos | Sem histórico real | Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z; guia Shift+/; proteção dos campos de texto e números mantida. |
| Desfazer/refazer | Botões com aviso, sem operação | Histórico de edições da prévia (metadados de camada, imagem importada, seleção, materiais, textos, quadros e timeline), até 32 operações e orçamento aproximado de 256 MiB de imagens compartilhadas. Nova edição elimina a ramificação de refazer. Navegação não gera alterações. Histórico somente na sessão aberta; não é histórico de pinceladas nem timelapse. |
| Camadas | Adição sempre no topo | Inserção logo acima da selecionada. |
| Camada de seleção | Abria outro menu | Ativa a máscara; pincel/borracha pintam/apagam seleção, opacidade e espessura controlam o traço; cor fica indisponível. Selecionar camada normal volta ao modo normal. |
| Visibilidade | Solo só após soltar | Pressionar por 500 ms alterna Solo durante a pressão; soltar não causa outro toggle. Clique breve alterna visibilidade. |
| Camadas e miniaturas | Imagem importada sem miniatura própria; exclusão não descartava fonte | Miniatura da imagem importada; remoção/limpeza do conteúdo de prévia suportado; inversão e espelhamento da imagem/material; sem seleção parcial de material ou composição raster completa. |
| Painel de camadas | Podia manter estado de outro painel | Fecha a operação anterior, mantém fechamento ao clicar fora; controles incompatíveis ficam inativos ao selecionar a máscara ou bloquear a camada. |
| Importar imagem na camada | Abria catálogo genérico | Abre arquivo de imagem e o modo de posicionamento na camada de material. |
| Espelhar canvas | Aviso sem operação | Espelha a prévia existente, inclusive geometria de textos, quadros, máscara e materiais. |
| Galeria | Clique na obra pulava a visualização | Clique abre detalhes; Editar entra na tela de desenho; setas navegam entre obras; pressão longa abre ações. Esc e Ctrl+A na galeria. |
| Pincel/borracha | Acesso ao popup de ferramentas dependia de atalho ou clique no canvas | Botão combinado continua alternando com um toque; pressão longa ou clique direito abre ferramentas, inclusive no modo popup. |
| Animação | Configuração apenas por clique duplo | Clique em outro quadro seleciona; novo clique no selecionado abre configurações. Duração tem número e slider sincronizados; inserção, duplicação, remoção, ordem e duração entram no histórico. |

## Matriz da interface revisada

**Fluxo**: controles e caminhos existentes ou corrigidos. **Motor**: operação sobre pixels vetores/efeitos ainda depende do motor, e não deve ser confundida com funcionalidade final. Revisão de código + teste automatizado onde indicado; não equivalem à validação de todos os gestos em hardware.

| Superfície | Fluxo revisado | Limite atual |
|---|---|---|
| Início, galeria, pasta | Navegação, detalhes, seleção, menu de contexto, lixeira, importação/exportação local | Sem sincronização comercial/online |
| Nova obra | Modal, presets, dimensões, tipo desenho/animação, entradas numéricas | Sem necessidade de DPI na criação |
| Transformar | Abertura do modo, controles mover/perspectiva/malha | Transformação geral de camadas e seleção ainda não executada; posicionamento de material possui manipulação real de prévia |
| Varinha mágica | Seletor/propriedades, tolerância, expansão, máscara da prévia | Segmentação da composição de camadas completas e reconhecimento avançado dependem do motor |
| Laço | Seleção de ferramenta, modos, contorno, máscara | Integração de todas as operações na seleção raster definitiva pendente |
| Filtro | Isola catálogo e ajustes; cancelar restaura estado anterior; aplicar encerra o modo; categorias e parâmetros | Filtros ainda não processam pixels ao vivo |
| Pincel | Seleção separada das propriedades; catálogo, parâmetros, perfil individual, favoritos | Traçado raster e resposta à pressão pendentes; desenho da máscara funciona |
| Borracha | Alternância, perfil individual, tamanho e opacidade | Apagar raster pendente; apagar máscara funciona |
| Borrar | Catálogo e propriedades separados | Motor |
| Desfoque | Catálogo e propriedades separados | Motor |
| Caneta especial | Modos e ajustes, guia de cópia | Liquificar, cópia e traços especiais: motor |
| Balde | Seleção e parâmetros de preenchimento | Motor |
| Vetor | Controles, modos, parâmetros | Motor vetorial |
| Texto | Texto editável, tamanho, fonte, cores, posição, escala e rotação de prévia | Tipografia completa, camada individual e composição final |
| Quadros | Adição, divisão, seleção e edição de geometria | Integração de camada de quadros no motor |
| Conta-gotas | Amostragem, lupa, fonte, clique direito rápido | Composição complexa de camadas e precisão de cor |
| Tela | Tamanho, corte, rotação, espelhamento e modo de cor da prévia | Reamostragem de todas as camadas do motor; textura repetida com escala não uniforme bloqueada |
| Superior: visualização | Zoom, rotação, reset, referência, grade | Gestos multitoque não implementados |
| Superior: seleção | Máscara, inverter, selecionar opacos, ajustar, cores, copiar/colar/recortar da prévia | Seleção de todos os tipos de camada e motor |
| Superior: estabilizador | Parâmetros, opções e persistência | Algoritmo de estabilização |
| Superior: formas | Escolha e seus ajustes | Rasterização das formas e geometria avançada |
| Superior: régua | Guias, manipulação e opções | Restrição do traço pelo motor |
| Superior: materiais | Catálogo local, favoritos, histórico, importação, posicionamento, perspectiva e malha | Biblioteca remota e 3D |
| Superior: preferências | Configurações, backup, atalhos, curva de pressão | Toque simultâneo, tablet físico, pressão/tilt do motor |
| Inferior: tipo de ponta | Acesso às propriedades da ferramenta atual; perfis distintos | Prévia do pincel real |
| Inferior: cor | Opacidade, seletor, componentes, histórico, paleta | Gestão de cor final e precisão do motor |
| Inferior: ocultar / voltar | Alternância de barras, menus e retorno; clique externo fecha painéis | Testes em diferentes DPI/escalas físicas |
| Inferior: camadas | Opacidade, mesclagem, recorte, alfa, solo, seleção, ordenação, edição da prévia | Mesclagem renderizada, máscaras, grupos, duplicação raster independente, exportação individual, tipos especiais |
| Tamanho / opacidade | Slider, passos, pressão contínua e entrada numérica validada | Pressão e dinâmica da ponta |
| Animação | Timeline, FPS, duração, onion skin, reprodução, import/export APNG, sequência PNG, MP4 via FFmpeg | Motor raster por quadro, áudio/vídeo avançado, validação física |

## Testes
- `tests/model_tests.cpp`: ordem de inserção acima da camada ativa, além dos testes anteriores de modelo e timeline.
- `--behavior-smoke`: histórico, descarte de refazer após uma nova edição, entrada/saída de máscara, traço/borracha de seleção, gestos Z/R e tamanho com Alt+Ctrl, histórico estrutural de animação.
- `--interaction-smoke`, `--animation-smoke`, `--smoke`: suites anteriores; mantidas no workflow Windows.
- Regressão manual recomendada no Windows 10 com mesa digitalizadora: foco e clique externo, gestos simultâneos, pressão prolongada, dialogs, escala 100/125/150%, pressão, animação.


## Correção de abertura da animação
O seletor do modal de criação mantinha uma referência a uma variável local já destruída ao alternar de Ilustração para Animação. A rotina agora guarda o ponteiro do widget por valor e libera o estado do modal no fechamento. Também agenda o salvamento depois da criação.

O teste de animação percorre o botão Novo da galeria, alterna o tipo várias vezes, verifica os modelos, limites e FPS, cria a tela, retorna à galeria e reabre a obra por Informações da obra → Editar. O workflow captura tanto a criação de animação quanto o editor com a timeline. Este teste verifica o caminho de interação que não era exercitado pelo teste anterior, que construía a animação diretamente no modelo.
