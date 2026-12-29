# Composição de camadas: 28 modos

O editor mantém a organização e as cores existentes. Os identificadores de mesclagem já gravados nos projetos permanecem estáveis (0–27); não é necessária migração de arquivo.

- 0–7: Normal, Multiplicação, Tela, Sobrepor, Escurecer, Clarear, Adicionar e Diferença.
- 8–13: Superexposição de cor, Superexposição linear, Cor mais escura, Subexposição de cor, Subexposição linear e Cor mais clara.
- 14–21: Luz suave, Luz intensa, Luz vívida, Luz linear, Luz pontual, Mistura sólida, Inversão e Exclusão.
- 22–27: Subtrair, Dividir, Matiz, Saturação, Cor e Luminosidade.

## Implementação

`src/layer_blend.hpp` contém o cálculo independente do Qt. `src/layer_blend_qt.hpp` usa a composição nativa do Qt quando equivalente e calcula os demais modos diretamente sobre os canais pré-multiplicados. O compositor usa alfa source-over para preservar a cobertura e evita recalcular pixels completamente transparentes. A composição ocorre depois de aplicar opacidade e recorte. Adicionar e superexposição linear são aliases para soma limitada dos canais; não somam artificialmente o alfa. Cor mais clara/escura compara a soma dos três canais, sem misturar canais de cores distintas. Inversão usa a cobertura da camada superior como máscara para inverter a cor de fundo. Nos modos de cor não separáveis, a luminosidade é definida pelos pesos 0,30/0,59/0,11.

## Verificação

- Testes puramente C++ com vetores de referência para cada modo, invariantes de matiz/saturação/luminosidade, transparência, limites de canais e pré-multiplicação.
- Auditoria gráfica usa o compositor real do editor para os 28 modos com duas camadas parcialmente transparentes, recorte com modos personalizados, troca de modo e persistência de arquivos/quadros.
- As diferenças de arredondamento nas rotinas nativas do Qt são toleradas em até quatro unidades nos canais de oito bits.

## Limites

O resultado é uma implementação própria em RGB de oito bits. Não há validação pixel a pixel contra outro aplicativo, conversão ICC por camada, composição HDR/linear-light, aceleração GPU ou composição completa de grupos nesta etapa.
