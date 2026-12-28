# Implementação após auditoria do modo de animação

Referência funcional: manual público do ibisPaint (capítulos 176–178: animação, vídeo, áudio).
O design Paint Interface anterior é mantido; a faixa de vídeo só aparece após ativação pelo menu de animação.

| Área | Implementação |
|---|---|
| Quadros | Adição, duplicação, remoção, importação, duração, ordenação e miniaturas atualizadas após o fim de uma edição. |
| Onion skin | Anteriores/seguintes/ambos, 1–5 vizinhos, opacidades, cores por vizinho e ajustes com prévia. Configurações novas: ambos, última opacidade relativa 50%. |
| Reprodução | Repetição, ida e volta, única, parar por clique ou teclado, prévia até 1024 px e duração do ciclo correta. |
| Conversão | 60 FPS com arredondamento acumulado, preservação de conteúdo, desfazer/refazer, modo ida e volta desativado no vídeo. |
| Linha do tempo | Régua, cursor, zoom, rolagem horizontal/vertical, altura e encaixe de clipes. |
| Desenho | Faixas independentes contíguas, composição, edição de duração, arraste e troca de faixa (não remove o último clipe de uma faixa). |
| Áudio | Importação de áudio de arquivo ou vídeo, múltiplas faixas, volume geral/por faixa/por clipe, mudo, corte, duração, repetição, duplicação, exclusão, relocalização. |
| Exportação | APNG e PNG, MP4/MOV com áudio misturado e qualidade/resolução selecionáveis. |
| Persistência | Formato próprio v2 para vídeo; v1 continua abrindo. Caminhos de áudio locais e relocalização, sem copiar mídia para o arquivo do projeto. |

## Validação

- Testes C++ independentes de Qt: conversão de duração e limites, leitura temporal, validação e colisões de áudio.
- Smoke de Windows ampliado: miniaturas, clique para interromper, conversão/undo/redo, duas faixas e composição,
  ajuste de clipe, persistência, áudio PCM, exportação APNG e MP4/MOV com FFmpeg.
- Captura adicional do editor de vídeo; captura do editor convencional preservada.
- O dispositivo de áudio real, gestos de caneta e latência devem ser verificados manualmente.
- Dependência: FFmpeg externo com libx264/AAC para importação de áudio e vídeo; Qt Multimedia integrado.
- Limites deliberados: 10 min (vídeo), até 12 faixas de cada tipo, 240 cels/faixa e 240 clipes de áudio.
- A implementação continua usando o compositor de prévia existente, não um motor raster final.
