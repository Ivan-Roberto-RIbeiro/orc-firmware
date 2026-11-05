# Rejeição estreita do ruído observado no microfone — 20/10/2026

## Solicitação e limite da evidência

O usuário enviou uma captura do Audacity, com microfone encostado na garganta
em repouso, pico indicado de aproximadamente 60 Hz/-28,4 dB e picos menores
compatíveis com 120/180 Hz. Pediu no máximo cinco filtros, preservar quanto
possível frequências acima de 300 Hz e gate com 85% do máximo em 500 ms.
A imagem não fornece áudio bruto, perfil da gravação, largura exata dos picos
ou origem do ruído. Não se conclui que seja exclusivamente ruído corporal:
60 Hz e múltiplos também são compatíveis com interferência elétrica.

## Implementação e parâmetros

Três biquads notch na taxa intermediária de 4.000 Hz, comuns aos perfis:

| Centro | Largura individual a -3 dB | Q |
|---:|---:|---:|
| 60 Hz | 6 Hz | 10 |
| 120 Hz | 6 Hz | 20 |
| 180 Hz | 6 Hz | 30 |

Pipeline: codec/I2S 48k → FIR 48k/4k → **3 notches** → FIR ECO 4k/2k quando
ECO → gate → PCM8 → LZ4/raw → BLE. São cinco estágios de filtragem em ECO
(dois FIRs e três biquads), quatro em Precision. Não se aplicam ao sEMG/IMU.
Os FIRs anteriores permanecem: ECO 200–940 Hz, Precision passa-baixa 1,5 kHz.
O limite acima de 300 Hz refere-se ao efeito **adicional** dos notches, não
remove a atenuação anti-alias já existente. Nenhum ganho de recuperação foi adicionado.

`board_audio_notch_filter.h` contém coeficientes Q30 gerados por
`docs/design_mic_notches.py` com scipy.signal.iirnotch. `board_audio.c` executa
DF1 com estados PCM de 12 bits fracionários e acumuladores de 64 bits, sem
ponto flutuante na ISR. Estados limitados a ±2^29 (±131.072 unidades PCM)
previnem overflow; saída final satura em PCM16. Três seções custam 15 produtos
inteiros por amostra de 4 kHz (~60 mil/s), mais somas, divisões e movimentação.
Não foi medido o tempo de ISR na placa.

Estados pertencem à ISR e são zerados junto dos FIRs na troca de geração.
Não há buffer/delay artificial novo, mas IIR é causal, muda fase e tem transitório
após reset/START/troca de perfil. Polos têm raio ~0,9953; a envoltória de uma
condição inicial cai cerca de 60 dB em ~0,37 s (não é limite universal de
assentamento). A janela de descarte FIR não foi aumentada para esse tempo.
Espere a captura estabilizar antes de B4; após START pode haver transitório.

Gate: porcentagem em RAM (`gate_percent`), padrão **85%**, ajustável de 1 a 100%
pela workstation; antes desta evolução era uma constante de 85% (originalmente 100%).
Limiar = `(pico_PCM16 * gate_percent + 50) / 100`, arredondado ao inteiro mais próximo.
Exemplo: pico 10.000 → limiar 8.500; pico zero → zero.
Mantém 500 ms, ataque 5 ms, hold 100 ms, release 50 ms. Clipping ainda é
avaliado no pico original (>=32767), mesmo que o limiar reduzido caiba em PCM16.
O gate abre com pico do bloco acima do limiar; 85% o torna mais sensível,
inclusive a ruído residual. Não é subtração/cancelamento de ruído contínuo.
`...def3` já transporta o limiar calculado; sem alteração de layout/protocolo.

## Verificação numérica realizada

Ambiente offline: NumPy 2.5.2, SciPy 1.18.1. Não são dependências novas do MCU
nem da workstation. Métricas em `docs/mic_notch_metrics.json`.

- Polos dos coeficientes Q30 dentro do círculo unitário.
- Máxima alteração adicional de magnitude em 300–2.000 Hz: **0,008342 dB**.
- Modelo inteiro com tons PCM16 de amplitude 8.000, após 2 s de estabilização:
  aproximadamente -90,28 dB (60), -92,75 dB (120), -87,27 dB (180).
  Não prometer essas rejeições para o ruído real, frequência variável ou PCM8.
- Em ±1 Hz dos centros, resposta linear calculada de aproximadamente -10 dB.
- Sequências de DC ±escala cheia, alternância, ruído e silêncio: nenhum estado
  atingiu o limite interno; silêncio final zero. Saída PCM16 continua saturável.
- Limite de acumulador conferido pela soma absoluta dos produtos e no modelo.
- Gate conferido numericamente em todos os picos 0–32768, incluindo arredondamento.
- Inspeção estática/formatador/whitespace; **sem build, flash, teste físico ou
  testes da workstation**, conforme instruções do usuário e AGENTS.

Coeficientes e modelo não substituem execução do C no MCU. Regravar é tarefa
do desenvolvedor. Após gravação, conferir RTT dos notches e gate 85%, recalibrar
B4, comparar o mesmo trecho/silêncio sem normalização independente e observar
RX/Lost/slab. Novo teste deve preservar o perfil e taxa do WAV.

## Arquivos e impacto

- Firmware: board_audio.c + novo header; orc_controls.c; sensor_hub.c (somente
  correção de texto antigo 100–940 para 200–940 no log de seleção).
- Guias dos controles/multimodo/microfone, este guia, gerador/métricas, resumo
  do firmware; docs/orc.md e resumo da workstation sincronizados.
- Sem mudança de UI executável, codec/PGA, taxas, LZ4, Bluetooth ou gateway.

Referência de projeto:
https://docs.scipy.org/doc/scipy/reference/generated/scipy.signal.iirnotch.html


## Ajustes pela workstation — 20/10/2026

Em **ORC → Configuração**, use os cortes inferior/superior e porcentagem do gate,
**Aplicar no DK** e **Ler do DK**. Aplicar exige stream e calibração parados.
Cortes inferiores: 0/100/150/200/250/300 Hz; superiores ECO: 500/700/940 Hz;
Precision acrescenta 1200/1500 Hz. Gate 1–100%, padrão 85%, janela 500 ms.
Mudar banda exige nova calibração B4; mudar só a porcentagem recalcula o
limiar a partir do pico guardado. Valores em RAM; reset restaura padrões.
Notches 60/120/180 permanecem. Precision personalizado acrescenta 40 ms de
atraso de grupo; padrão 0–1500 mantém o caminho anterior.
Requer firmware Audio DK com UUID ...def4 e, via USB, gateway v3.
Sem suporte, os campos ficam indisponíveis; não são controles apenas visuais.
Contrato, limites, consumo e verificações: `C:/orc-firmware/docs/audio-settings.md`.
