# Camadas raster independentes

O editor nativo mantém a organização visual e as cores do projeto. A imagem principal dos projetos antigos continua legível; outras imagens são armazenadas por identificador da camada. Arquivos com múltiplas imagens usam o formato interno PaintInterface-project-2, evitando que versões antigas os interpretem como uma obra de camada única.

## Operações integradas

- Pincel, borracha, balde, laço de pintura, gradientes, recortar/copiar/colar, inversão, espelhamento e transformação editam a imagem da camada selecionada.
- Miniaturas independentes, ocultação, ordem de composição, opacidade e bloqueios de camada/alfa.
- Multiplicação, tela, sobrepor, escurecer, clarear, adicionar, diferença, superexposição/subexposição de cor, luz suave, luz intensa e exclusão. Os modos restantes continuam apresentados, mas usam composição Normal até serem implementados.
- Recorte usa o alfa da camada imediatamente inferior não recortada; uma sequência recortada compartilha a mesma base. A composição ocorre sobre pixels transparentes antes da visualização, não diretamente sobre o padrão xadrez.
- Duplicação com compartilhamento implícito dos pixels; exclusão, limpeza e criação de camada a partir do canvas. Mesclar abaixo funciona para duas camadas raster normais, visíveis, não recortadas e desbloqueadas, sem materiais ou recorte dependente acima.
- Redimensionar e transformar o canvas aplica a operação a todas as imagens raster. Histórico, galeria, referência, exportação e quadros de animação incluem as imagens adicionais.
- Novas camadas usam a resolução original do documento até 16 milhões de pixels e resolução proporcional reduzida acima disso. A criação de uma imagem adicional é limitada por orçamento lógico de 512 MiB de rasters; histórico existente retém até 32 passos/256 MiB. Imagens importadas já existentes preservam a resolução. O formato de arquivo mantém seu limite anterior de 256 MiB serializados.

## Limites

Ainda não é um motor de tiles ou compositor completo de grupos. Texto e quadros continuam como os objetos globais do editor; materiais permanecem editáveis e a mesclagem recusa materiais. Não são implementados nesta etapa todos os 28 modos, pintura em pastas/ajustes, filtros, pressão de mesa, pincéis texturizados ou aceleração GPU. Operações de mesclagem que alterariam modos dependentes da pilha são recusadas. Os limites de memória são conservadores, não uma medição exata do consumo do processo.

A auditoria gráfica cobre independência de pixels, ordem, ocultação, opacidade, multiplicação, recorte, seleção de opacidade, duplicação, arquivos, renderização de quadros, mesclagem e desfazer, resize e exclusão da camada principal.
