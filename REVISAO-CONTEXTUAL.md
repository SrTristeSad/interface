# Revisão contextual do editor

A revisão usa as capturas fornecidas pelo usuário para estudar fluxo, não reproduzir a aparência do programa de referência. Mantém o tema azul-marinho translúcido, tipografia, ícones e organização própria do Paint Interface.

## Alterações
- Campos avançados: legenda e número editável na linha superior, trilho redimensionável e ajustes por passos abaixo. Expansão da varinha e do balde aceita frações de pixel.
- Barra contextual automática para varinha, laço, canetas especiais, balde, vetor, quadros e conta-gotas. Os controles gerais de espessura/opacidade aparecem apenas nas ferramentas de traço, sem duplicar o editor completo.
- Janela avançada ancorada à família de comandos; atalhos superiores mantêm seus menus próximos à origem. Edição de texto selecionado, criação de quadros, ajuste da grade e transformação suspendem a área de controles comuns.
- Varinha: composição da seleção, limite por cor/opacidade e fonte (tela, camada atual ou específica). Balde dispõe dos controles de configuração equivalentes.
- Canetas especiais: oito perfis de interface incluindo gradientes linear/radial; parâmetros preservados por perfil.
- Quadros: prévia do contorno na tela antes da confirmação, sem gravar a prévia na arte.
- Transformação: na camada da imagem de prévia importada, visível e desbloqueada, movimentação, escala, rotação, perspectiva de quatro cantos e deformação por malha. As alças e a prévia funcionam antes de aplicar; cancelar não modifica a imagem. A malha utiliza quadriláteros projetivos por célula e suavização da amostragem, não uma superfície de deformação curvada. A confirmação integra a imagem de prévia ao histórico do projeto.

## Limites
A interface continua sendo uma aplicação nativa C++/Qt com superfície de prévia, não o motor raster multicamada definitivo. Pincel básico, borracha e gradientes passaram a operar na prévia (ver REVISAO-TRACOS.md). Liquificação, cópia por pincel, vetores e filtros ainda dependem do motor correspondente. As preferências visuais não foram substituídas.

## Preenchimento e transformação de materiais
- Varinha e balde compartilham detecção de regiões por cor ou opacidade, referência de camada/tela, expansão e uma heurística de fechamento de lacunas de um pixel da referência. O modo de áreas não pintadas reconhece baixa opacidade. A opção sob a linha acrescenta uma margem de preenchimento atrás dos pixels existentes.
- Balde: clique para preencher/apagar região conectada; arraste contínuo opcional; modos de preenchimento e apagamento de polígono desenhado pelo usuário. Respeita seleção, camada bloqueada e bloqueio alfa. As operações alteram a imagem raster de prévia e são integradas ao histórico.
- A transformação de um material colocado altera sua posição, escala, rotação, perspectiva ou malha sem rasterizá-lo. Cancelar recupera o objeto original; aplicar salva o objeto editável na mesma camada.
- Limites: apenas a camada raster de prévia existente (ou inicialização de uma prévia vazia), não pintura em múltiplas camadas raster independentes. A detecção de lacunas é uma aproximação dependente da resolução da máscara; polígonos não reconhecem automaticamente áreas internas. Transformação de materiais exige a camada inteira, sem seleção parcial.

## Validação
Os testes do modelo foram compilados e executados localmente com g++. Os testes gráficos, de animação e de comportamento da aplicação nativa e as capturas adicionais são executados pelo workflow Windows x64 (Qt 6). A revisão acrescenta verificações da visibilidade contextual, da edição decimal, dos perfis de caneta e do cancelamento de transformação. A revisão de preenchimento acrescenta testes de regiões conectadas, lacunas e transparência, além de verificações gráficas do balde, histórico, bloqueio alfa e confirmação/cancelamento de materiais. O estado do workflow deve ser consultado no GitHub.


**Atualização:** a etapa posterior de camadas raster independentes está em REVISAO-MULTICAMADAS.md. As restrições anteriores à camada única não representam mais o estado atual do editor.
