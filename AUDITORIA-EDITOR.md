# Auditoria da interface — atualização
A estrutura visual aprovada permanece: barras, ícones e controles flutuantes, painel de camadas, criação sem DPI e galeria simplificada. A interface é uma casca gráfica em C++/Qt; não inclui um motor raster completo.

## Implementado nesta revisão
- 28 opções de mesclagem, mantendo os índices dos oito modos anteriores.
- Controles parametrizados para os 76 filtros do catálogo, incluindo curvas editáveis; os parâmetros são rascunhos próprios para integração futura, não uma reprodução literal de outro programa.
- Tipos de camada registrados no modelo (raster, grupo, vetor, ajuste, 3D e texto).
- Prévia do documento no painel de camadas; visibilidade e opacidade da imagem importada respeitadas na prévia.
- Galeria: detalhes/visualização com navegação, duplicação, ordenação, lixeira e restauração por menu contextual.
- Projeto local .paintproj, exportação/importação, salvamento da galeria no diretório de dados da aplicação e autosave da sessão. Dados editáveis guardados: metadados de camadas, imagem base, materiais posicionados, textos, quadros, seleção e miniatura. Guias, vistas e configurações específicas de obra ainda não são serializadas.
- Preferências: importação de backup, curva de pressão interativa, persistência dos ajustes e das coleções de pontas.
- Editor local de padrões de ponta (128×128, pincel/borracha/importação PNG), coleções independentes, favoritos, importação/exportação de pontas em .paintbrush, ajustes em backup e importação de fontes (sessão). Paleta reordenável por menu contextual. Biblioteca local de materiais, favoritos e histórico persistentes.
- Atalhos Ctrl+C/X/V para seleção na tela e editor de atalhos existentes. Arrastar arquivos para a galeria. Diagnóstico do smoke test com número da linha em arquivo e saída no CI.

## Limitações / pendências de integração
- Motor de pintura: traçado, borracha, preenchimento, borrar, desfoque, caneta especial, vetor, ajuste, mesclagem, máscaras, pastas hierárquicas e histórico de desenho. Tipos e parâmetros não são algoritmo executado.
- Filtros: interface de ajustes; não há prévia/efeito raster aplicado ao documento. Valores são uma proposta de integração, não paridade comprovada com outro aplicativo.
- Camadas: tipos registrados ainda não organizam objetos em hierarquia; faltam composição completa, miniaturas individuais de todo tipo, exportação de camada, retículas, PSD editável.
- Pincéis: falta prévia produzida pelo motor; importação local não é compatível com QR de terceiros.
- Transformação, seleção e régua: implementação completa depende do motor, os controles já existentes foram preservados.
- Faltam histórico/timelapse real, editor de vídeo com áudio, modelos 3D, configurações completas de tablet e gestos, recursos avançados da biblioteca de materiais; serviços comerciais/online fora de escopo.
- Teste Qt/Windows depende do GitHub Actions. O teste do modelo pode ser executado independentemente com CMake -DBUILD_GUI=OFF.

Não há afirmação de paridade completa; esta revisão completa vários painéis e fluxos sem alterar a distribuição das barras.

## Modo de animação
- Projeto separado, faixa de quadros, criação, importação de imagem, duplicação, exclusão, reordenação, duração por quadro, FPS e reprodução (repetir, ida e volta, uma vez). Onion skin configurável.
- Persistência dos quadros editáveis e parâmetros, APNG nativo, sequência PNG com manifesto e MP4 com FFmpeg externo.
- Novos testes de timeline e smoke de animação separados. Não inclui motor de pintura raster nem editor de vídeo com áudio.

## Interações dos controles nativos
- Separação entre escolha da ferramenta e propriedades; menu de propriedades vinculado à ferramenta vigente.
- Entrada numérica reutilizável para QSpinBox/QDoubleSpinBox com valores exatos, sinal/decimal condicionais, avanço de campo, validação e sincronização de deslizadores.
- Proteção contra atalhos do editor em campos de texto, clique externo sem aplicar um valor incompleto; retorno ao instrumento anterior após filtros.
- Intensidade e espessura com passos pequenos e repetição; zoom ancorado no cursor.
- A referência de comportamento é o manual público do ibisPaint: [seleção e propriedades](https://ibispaint.com/lecture/index.jsp?no=4), [entrada numérica](https://ibispaint.com/newFeature.jsp). Não altera a identidade visual nem implementa o motor raster.

## Auditoria de comportamento
Veja [AUDITORIA-COMPORTAMENTO.md](AUDITORIA-COMPORTAMENTO.md) para as correções de interação, os testes e as pendências de integração.
