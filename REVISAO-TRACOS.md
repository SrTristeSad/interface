# Traços e canetas especiais

O editor nativo preserva a paleta, os controles contextuais e o fluxo de painéis existente.

- Pincel e borracha: clique para uma marca circular ou arraste para um traço contínuo. Espessura em pixels do documento, opacidade uniforme no mesmo gesto, composição por seleção e bloqueio alfa. A máscara de cobertura acumula o gesto, mas os pixels são compostos contra a imagem anterior, evitando escurecimento por sobreposição de carimbos.
- Tempo de espera do conta-gotas: com o atalho ativado, um clique curto desenha, arrastar inicia o traço e manter pressionado ativa o conta-gotas sem deixar tinta.
- Caneta especial: preenchimento e apagamento do polígono de laço; gradientes linear e radial por arraste, da cor atual à transparência ou à cor anterior, com inversão opcional. Linhas e polígonos do guia são temporários.
- Um gesto confirmado gera uma etapa de desfazer/refazer. Cancelamento da interação restaura os pixels anteriores, inclusive a ausência de imagem em uma obra vazia. A arte editada segue o mecanismo de armazenamento da prévia e de quadros de animação.
- Composição por retângulos modificados para traços; a máscara e o histórico usam QImage com compartilhamento implícito. 

## Escopo

Esta etapa implementa uma ponta circular básica, não o motor completo de pincéis, pressão da caneta gráfica, texturas, estabilização, formas, réguas de traço, liquificação, borrar/desfoque ou cópia por pincel. O motor de rasterização ainda trabalha na camada de prévia editável; uma obra nova usa a resolução de máscara limitada a 2048 pixels no maior lado, e as imagens importadas mantêm sua resolução. Não é ainda edição raster multicamada.

Os testes gráficos Windows incluem traço com cruzamento, opacidade, histórico, seleção, bloqueio alfa, apagar, preenchimento por laço, gradiente e cancelamento. A validação efetiva está no workflow do GitHub.


**Atualização:** a etapa posterior de camadas raster independentes está em REVISAO-MULTICAMADAS.md. As restrições anteriores à camada única não representam mais o estado atual do editor.
