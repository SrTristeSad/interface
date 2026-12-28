# Auditoria da interface do editor

**Escopo:** interface C++/Qt, sem motor de pintura. Comparação com a documentação pública do ibisPaint e com as decisões de simplificação do Paint Interface. Não é uma certificação de paridade completa de uma versão específica.

## Inventário

| Área | Estado nesta revisão | Limites |
|---|---|---|
| Barra lateral | 15 ferramentas acessíveis; painel contextual para as 13 que não são pincel/borracha | Pincel e borracha usam os controles globais e a biblioteca de pincéis |
| Barra inferior | 8 ações; valores editáveis sem caixas; alternância lápis/borracha | O seletor de ferramenta redundante foi omitido por decisão de design; desfazer/refazer de pintura pendentes |
| Atalhos superiores | Visualização, seleção, estabilizador, formas, régua, materiais e preferências | Preferências extra mantida conforme layout aprovado |
| Efeitos e filtros | Catálogo de 76 efeitos documentados, em 10 categorias; parâmetros específicos de brilho/contraste, MSL, tabela, gaussiano, mosaico e sombra | Demais parâmetros, curvas, prévias e aplicação de pixels pendentes |
| Régua | 8 tipos, controles de centro, ângulo, distância e divisões | Guias interativas e aderência ao traço pendentes |
| Formas e estabilizador | Modos de traçado, formas, contorno/preenchimento e parâmetros | Desenho e geometria interativa pendentes |
| Quadros | Adição, divisão, edição, margens, intervalos, espessura e cores | Manipulação de quadros no canvas pendente |
| Tela | Tamanho, proporção, âncora, resolução, rotação, reflexão e modo de cor | Alteração efetiva do documento e conversão de pixels pendentes |
| Transformação | Translação, escala, rotação, perspectiva, malha, alvo, interpolação | Manipulação de objetos e pixels pendente |
| Varinha e balde | Referência, tolerância, expansão, lacunas e modo | Seleção/preenchimento reais pendentes |
| Laço e seleção | Modos, parâmetros e comandos | Máscara, área por cor e operações de área pendentes |
| Caneta especial | Liquificação, laço de preenchimento/borracha, clonagem | Algoritmos pendentes |
| Vetor | Controles de traço e pontos | Modelo vetorial e seleção de nós pendentes |
| Texto | Conteúdo, fonte, tamanho, alinhamento, cor, contorno, espaçamento | Camadas de texto e manipulação no canvas pendentes |
| Borrar, desfoque, conta-gotas | Controles de intensidade, tamanho ou fonte de amostragem, conforme ferramenta | Amostragem e processamento pendentes |
| Pincéis e cor | Biblioteca inicial, busca, prévia sintética, espessura, opacidade, cor e paleta | Pincéis personalizados, importação, favoritos, parâmetros avançados e biblioteca completa pendentes |
| Camadas | Visibilidade, ordem, solo, opacidade, fundo, mesclagem básica, recorte, bloqueios; acesso à seleção e menu de camadas especiais | Modelo de pastas, vetores, ajustes, 3D, retículas, papel e mesclagens adicionais pendentes |
| Materiais | Categorias e escolha de imagem local | Conteúdo e importação real pendentes |
| Visualização | Zoom, pan, rotação, grade e referência | Opções avançadas e avaliação detalhada dos atalhos Windows pendentes |
| Saída, exportação e preferências | Retorno à galeria e preferências básicas existentes | Menu completo de exportação, formatos, gravação e atalhos de entrada pendentes |

## Referências funcionais

- [Barra de ferramentas](https://ibispaint.com/lecture/index.jsp?no=4)
- [Índice de tutoriais, filtros, réguas e formas](https://ibispaint.com/lecture/index.jsp)
- [Divisão de quadros](https://ibispaint.com/lecture/index.jsp?no=38)
- [Tamanho da tela](https://ibispaint.com/lecture/index.jsp?no=39)
- [Transformação](https://ibispaint.com/lecture/index.jsp?no=154)
- [Preenchimento e varinha](https://ibispaint.com/lecture/index.jsp?no=82)
- [Painel de camadas](https://ibispaint.com/lecture/index.jsp?no=156)

Os painéis são originais, flutuantes, mantêm a área de desenho e podem ser fechados clicando no canvas. Ajustes desta revisão ficam em memória; não são operações de pintura.

### Revisão visual
Os seis painéis de efeitos, régua, quadros, tela, estabilizador e formas foram redesenhados com seletores ilustrados, controles contextuais e amostras esquemáticas originais. A amostra de filtro é demonstrativa, não uma prévia de edição do documento; a prévia de quadros é um diagrama de configuração. Barras, canvas e painel de camadas preservados.
