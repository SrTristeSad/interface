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
A interface continua sendo uma aplicação nativa C++/Qt com superfície de prévia, não o motor raster multicamada definitivo. Pintura, balde, liquificação, gradientes, cópia por pincel, vetores e filtros ainda dependem do motor correspondente; algumas opções de lacunas, áreas não pintadas e sob a linha são configurações preparadas para esse motor. A transformação raster não se aplica automaticamente a todas as camadas, textos, materiais ou quadros. A criação de quadros continua usando os objetos de prévia existentes. As preferências visuais não foram substituídas.

## Validação
Os testes do modelo foram compilados e executados localmente com g++. Os testes gráficos, de animação e de comportamento da aplicação nativa e as capturas adicionais são executados pelo workflow Windows x64 (Qt 6). A revisão acrescenta verificações da visibilidade contextual, da edição decimal, dos perfis de caneta e do cancelamento de transformação. O estado do workflow deve ser consultado no GitHub.
