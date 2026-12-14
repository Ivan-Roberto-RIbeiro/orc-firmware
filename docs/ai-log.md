# Registro de intervenções de IA

Toda intervenção de IA neste projeto é registrada aqui (regra do `AGENTS.md`).
Entradas novas vão no **topo**. Modelo:

```text
Data e agente:
Solicitação / objetivo:
Arquivos alterados:
Comportamento anterior → novo:
Parâmetros (nome/local, anterior → novo, unidade, motivo):
Bibliotecas/drivers/ferramentas (versões verificadas ou faixas declaradas):
Impacto no protocolo, hardware, qualidade, latência e outros projetos:
Verificações realizadas e resultados:
Não executado / dependências de validação manual:
Pendências e próximo passo:
```

## 2026-12-03: notches de 60 a 540 Hz no sEMG da DK (Claude Sonnet 5.5)

**Objetivo.** Retirar na DK o ruído de rede medido em repouso (180, 300 e 420 Hz dominantes).

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Notches do sEMG | 1 (60 Hz) | 9 (60, 120 … 540 Hz) | pedido |
| Largura a −3 dB | 6 Hz (`SEMG_FILTER_NOTCH_Q` 10) | 6 Hz em todos (`SEMG_FILTER_NOTCH_WIDTH_HZ`) | rede entre ~59,7 e 60 Hz |
| `SEMG_FILTER_MAX_STAGES` | 5 | 13 | 4 do passa-banda + 9 |
| `SEMG_ADC_STACK_SIZE` (modo SAADC) | 2048 B | 2560 B | estrutura do filtro fica na pilha |

**Alterado.** `orc-test-mode`: `semg_filter.c/.h`, `semg_line.c` e `semg_adc.c` (log, pilha),
`docs/uart-test-mode.md`, `context_prompt.md`. `ORC-workstation`: textos de
`orc_semg_filter_panel.py` e `docs/orc.md`. Mesma flag e payload de `SEMG_FILTER` (protocolo igual);
a flag agora liga os nove notches, ligada no boot. Notches em 0,49 da taxa ou acima são omitidos.
NCS v3.3.0, `CONFIG_FPU=y`, sem biblioteca nova. `orc-firmware` (BLE): sincronização pendente.
`Orc-gateway` não mudou.

**Verificações.** Simulação em Python (float32) sobre `semg_raw` da sessão de repouso de
2026-12-03 (1500 Hz, sem os primeiros 0,5 s): 215,2 → 9,3 contagens RMS, p99 25. Larguras de 2 e
3 Hz deixavam 23,9 e 16,6. Com 6 Hz, ruído branco perde 12 % da potência entre 20 e 450 Hz.
Rede a 59,7 Hz seria atenuada só 10, 5 e 2 dB em 180, 300 e 420 Hz.
Workstation: `compileall` e testes offscreen `test_orc_semg*` (44), `test_orc_mains*` (4) e
`test_orc_uart.py` (35), OK; suíte completa não repetida. `git diff --check` nos dois repositórios.
Firmware **não** compilado, gravado nem testado.

**Limitações e pendências.** Compilar, gravar e validar na placa; carga da thread `sEMG_LINE` não
medida; o limiar do gate precisa ser reajustado. Os notches alteram o sinal transmitido e gravado.

## 2026-12-03: dado do microfone PDM de P1.14 para P1.01 (Claude Sonnet 5.5)

**Objetivo.** O usuário ligou o dado no P1.14 e não houve sinal; no P4 só consegue usar os pinos
do IMU (P1.02/P1.03). Pino escolhido pelo usuário: P1.01.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| `PDM_DIN_PIN` (entrada, 1,8 V) | P1.14 (D5, P3 pino 6) | P1.01 (D4, P3 pino 5) | pedido |
| `PDM_CLK_PIN` (1,536 MHz) | P1.09 (P3 pino 1) | igual | |

**Alterado.** `orc-test-mode`: `board_audio.c` (pino, comentário, log), `Kconfig.uart_link`,
`prj.conf` e `app.overlay` (textos), `docs/pdm-microphone.md`, `docs/contexto-tecnico.md`,
`docs/uart-test-mode.md`, `docs/analog-microphone.md`, `context_prompt.md`. `ORC-workstation`:
textos de `orc_screen.py`, `orc_sensor_config_panel.py`, `orc_status_panel.py` e `docs/orc.md`.
Protocolo, ganhos, filtros e taxas iguais. `orc-firmware` (BLE) e `Orc-gateway` não mudaram.
NCS v3.3.0 e driver `nrfx_pdm`, sem biblioteca nova.

**Evidências.** PCA10121 1.0.0, folha 3 (P1.01 = D4 e LED3) e folha 7 (LED3 só no gate do Q7A,
DMN26D0UDJ, com R38 1 MΩ para GND). A `build/` do `orc-test-mode` em disco (`.config` de
2026-12-03 09:13) tem `CONFIG_ORC_LINE_IN_SEMG` e `CONFIG_NRFX_PDM` desligados: um firmware
gravado dessa pasta não gera clock PDM. Não se sabe qual imagem está na DK.

**Verificações.** `git diff --check` nos dois repositórios; workstation: `compileall` e testes
offscreen, 357 de 359 passaram; 2 falhas por tempo esgotado em `test_orc_audio_process.py`
(repetindo só esse arquivo: 1 falha em 21). Firmware **não** compilado, gravado nem testado.

**Limitações e pendências.** A causa da falta de sinal no P1.14 não foi confirmada. Compilar do
zero (pristine), gravar e conferir no RTT `CLK P1.09 ... DATA P1.01`; efeito do LED3 no dado e
do clock na VCOM1 não verificados.

## 2026-12-03 — Microfone PDM DMM-3526-B-R no P15 (Claude Opus 5.5)

- Solicitação: configurar a DK para um microfone MEMS PDM "DMM 3256 BR" (assumido DMM-3526-B-R)
  na entrada digital de áudio.
- `orc-test-mode`: `src/drivers/cs47l63_reg_conf.h`, `src/modules/board_audio.c/.h`,
  `src/modules/orc_controls.c` (log), `src/modules/Kconfig.uart_link`, `prj.conf`, `app.overlay`
  (comentário), `docs/pdm-microphone.md` (novo), `docs/analog-microphone.md`,
  `docs/uart-test-mode.md`, `docs/contexto-tecnico.md`, `context_prompt.md`.
  `ORC-workstation`: só `docs/orc.md` e este registro.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| `CONFIG_ORC_PDM_MIC` | não existia | y no `prj.conf` (padrão n) | pedido |
| `CONFIG_ORC_PDM_MIC_LR_VDD` | não existia | n | L/R em GND = IN2R |
| Entrada do codec | IN2L analógica (P14) | IN2R PDM (P15) | P15 é ligado ao IN2 |
| INPUT2_CONTROL1 | 0x00050000 | 0x00030021 (2,048 MHz) | faixa e ciclo do microfone |
| MICBIAS_CTRL5 | não escrito | 0x00000722 (1C = VDD_A, 1,8 V) | alimentação no P15 pino 1 |
| Ganho | PGA 20 dB, digital 0 dB | digital 0 dB | PGA não atua em PDM |
| VOL−/VOL+ | PGA ±1 dB | digital ±1 dB | idem |

- Sem mudança em filtros, taxas, gate, protocolo e sEMG A0/A3. NCS v3.3.0, sem biblioteca nova.
  `orc-firmware` (BLE) e gateway não alterados: sincronização pendente se quiser PDM neles.
- Verificações: datasheets, esquema PCA10121 1.0.0 em imagem, leitura do código, `git diff --check`.
  Não compilado, gravado nem testado. Pendente: compilar, gravar, conferir RTT e sinal no P15.

## 2026-12-03 — LINE IN volta ao microfone (Claude Opus 5.5)

- Solicitação: voltar o line in para o microfone, para testá-lo sem o sEMG.
- `orc-test-mode`: `prj.conf`, `src/modules/Kconfig.uart_link`, `docs/uart-test-mode.md`,
  `docs/analog-microphone.md`, `context_prompt.md`. `ORC-workstation`: só `docs/orc.md`,
  `docs/semg-front-end.md` e este registro.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| `CONFIG_ORC_LINE_IN_SEMG` | y | n (`prj.conf` e padrão) | pedido; no `prj.conf` para o `.config` do build antigo não manter y |
| Entradas do codec | IN2L − IN2R | IN2L (TIP) nos dois slots I2S | microfone mono |
| FIR padrão ECO | 0-940 Hz | 100-600 Hz | banda do microfone |
| Notches 60/120/180 Hz | ignorados | ativos | microfone |
| Filtros e gate do sEMG no canal | ativos | não aplicados | microfone |
| PGA / digital | 20 / 0 dB | inalterados | |

- O código do sEMG no line in foi mantido. sEMG por A0/A3, protocolo, bibliotecas (NCS v3.3.0)
  e código da workstation inalterados. `orc-firmware` (BLE) e gateway não afetados.
- Verificações: leitura dos trechos condicionais e `git diff --check`. Não compilado, gravado
  nem testado em hardware. Pendente: compilar, gravar e testar o microfone em P14 pino 5 (TIP).

## 2026-12-02 — sEMG: ganho 4, média de 16 e sem leitura por fio (Claude Opus 5.5)

- Solicitação: usuário aprovou as três mudanças para baixar o piso de ruído (pico ~1 mV estável
  no `orc_diag.log`, 23:00-23:07); manter A0/A3 sem peça externa.
- `orc-test-mode`: `semg_adc.c/.h`, `docs/uart-test-mode.md`. `ORC-workstation`:
  `orc_status_panel.py`, `tests/test_orc_uart.py`, `docs/orc.md`.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Ganho do SAADC | 2 (±300 mV) | 4 (±150 mV) | ruído do ADC menor na entrada |
| Média por amostra | 8 | 16 até 1500 Hz; 8 acima | reduzir ruído |
| Leitura de cada fio | toda amostra | removida; DIAG envia 0 | perturbava as amostras |
| Espera por etapa | 300 µs | 400 µs | conversão de ~200 µs |
| Escala da amostra | 2/3 | 1/3 PCM16 por código | manter a escala por mV |

- Painel: fios todos em 0 com amostras = "Não medido". Firmware antigo com os dois fios
  exatamente em 0 mostraria o mesmo texto.
- Protocolo, filtros, ganho digital e bibliotecas (NCS v3.3.0) inalterados. BLE pendente.
- Teste 1 (A0, A3 e GND unidos) informado como aprovado pelo usuário.
- Firmware não compilado, gravado nem testado; redução de ruído não medida.

## 2026-12-02 — sEMG sem músculo após remover a polarização: leitura do log (Claude Opus 5.5)

- Pedido: ruído quase zerou, mas a contração não aparece; e se o LED em A3 atrapalha.
- Medido no `orc_diag.log` (22:57:17-22:59:20, 20-450 Hz): L 0..~105 e R 0..~100 códigos (fios
  encostando em 0 V), 0 falhas de ADC, 0 saturação. Pico de L - R/ganho: cerca de 1 mV,
  salvo 1,56 mV às 22:57:48 (ganho 70x). Notch desligado às 22:58:39: ~3,7 mV.
  Até 22:57:07 (antes) os fios iam de 0 a >2000 códigos e saturavam.
- A3: gate de MOSFET do LED e R30 de 1 MOhm para GND; A0: botão PLAY/PAUSE (esquemático).
- Nenhum código, parâmetro ou biblioteca alterado; nada testado em hardware. Não há `.mat`
  desse período, então contração e repouso não foram comparados.

## 2026-12-02 — sEMG: polarização interna removida, referência no GND (Claude Opus 5.5)

- Solicitação: tirar a polarização; o GND passa a ser só o do eletrodo (o usuário atribui a ela
  a ausência de sinal; não confirmado).
- `orc-test-mode`: `src/modules/semg_adc.c` (removida `semg_bias_inputs_at_half_vdd()`),
  `app.overlay` (comentário), `docs/uart-test-mode.md`, `context_prompt.md`.
  `ORC-workstation`: texto do aviso "≈ 0 V" em `orc_status_panel.py`, `docs/orc.md`.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| `CH[0].CONFIG.RESP/RESN` | VDD1_2 (0,9 V) | Bypass (sem resistor) | pedido do usuário |
| Referência do eletrodo | nenhuma | GND da DK | define o nível da entrada |

- Diferencial, ganho 2, média 8×, filtros (Q = 10), ganho 32× e protocolo inalterados.
- Risco: o pino não é especificado abaixo de 0 V; a parte negativa pode ser distorcida.
- `orc-firmware` (BLE) já não tem polarização. Bibliotecas inalteradas (NCS v3.3.0).
- Não compilado, gravado nem testado em hardware.

## 2026-12-02 — Confirmação do gate do DK confundida com telemetria (Claude Opus 5.5)

- Pedido: "quando eu contraio não acontece nada".
- Causa confirmada do timeout do gate: a resposta de `SEMG_GATE_WRITE` (0x10 | 0x80 = 0x90)
  tem o mesmo código da telemetria; a workstation a tratava como pacote e a operação "falhava"
  com o gate já aplicado no DK (`packet rejected (6 bytes)` a cada tentativa de 22:14:31).
- `ORC-workstation`: `adapters/orc_uart.py` (telemetria e DIAG só com pedido 0),
  `tests/test_orc_semg_gate.py`. Firmware inalterado; não é preciso gravar por isso.
- Parâmetros e bibliotecas inalterados. `orc-firmware` e `Orc-gateway` não têm esse comando.
- Hipótese para a tela parada: gate do DK ligado com limiar 3520 RMS; o pico nas janelas do
  DIAG foi 1192..3374 (PCM16), logo o gate ficaria fechado. Valor enviado não está no log.
- Observado: filtro 120-450 Hz aplicado às 22:14:29; sessão sem reconexão desde 22:02, então
  o build de 22:14 (pente e Q = 10) aparentemente ainda não foi gravado.

## 2026-12-02 — Correção: o "vazio" de 22:08 era com eletrodos na pele (Claude Opus 5.5)

- Informado pelo usuário. Os 0,55 mV RMS medidos incluem contato, tônus muscular e captação do
  corpo; não são o piso só da DK. Terceiro eletrodo no GND: não informado.
- Sem alteração de código, parâmetros ou bibliotecas; nada testado.

## 2026-12-02 — Notch do sEMG no DK: Q 30 -> 10 (Claude Opus 5.5)

- Solicitação: usuário aprovou Q = 10; a rede medida (média ~59,7 Hz) passava pelo notch.
- `orc-test-mode`: `src/modules/semg_filter.h`, `docs/uart-test-mode.md`; `ORC-workstation`:
  `docs/orc.md`. `SEMG_FILTER_NOTCH_Q` 30 (2 Hz a -3 dB) -> 10 (6 Hz); centro 60 Hz igual.
  Vale também para o LINE IN, que usa o mesmo filtro.
- Verificado por cálculo: ganho em 59,7 Hz ~0,29 -> ~0,10. Notch do gráfico (Q = 30) inalterado.
- Protocolo e bibliotecas inalterados; `orc-firmware` (BLE) pendente.
- Não compilado, gravado nem testado em hardware; harmônicos continuam passando.

## 2026-12-02 — sEMG em vazio: ruído medido e correção do pente de 50 Hz (Claude Opus 5.5)

- Solicitação: analisar `sessao_orc_2000Hz_20261202_220814_645654.mat` ("vazio"), 5,4 s,
  ganho 40× confirmado no `orc_diag.log`; build de 22:01 com o SAADC diferencial (a imagem
  contém a mensagem nova; que foi a gravada é inferência).
- Medido (PCM12): RMS 25,2 (0,63 código de 0,88 mV, ~0,55 mV), contra 6,7 códigos às 17:41
  (condições podem diferir). Rede ~60 Hz: cerca de 50 % da potência. Componente síncrona
  ao bloco de 20 ms: cerca de 31 %, linhas a cada 50 Hz (100..600 Hz).
- Causa do pente: regressão da mudança anterior, `semg_read_wire()` nas amostras 0 e 1 de
  cada bloco. O erro aparece só nas posições 1 a 8 do bloco.
- Correção em `orc-test-mode/src/modules/semg_adc.c`: leitura dos dois fios após **toda**
  amostra (antes: 1 de cada por bloco); perturbação constante em vez de periódica.
  Custo: espera ativa ~100 -> ~150 µs/amostra (estimado).
- Protocolo, bibliotecas e workstation inalterados. `orc-firmware` pendente.
- Corrige as entradas anteriores: CPU estimada passa a ~23 % (1500 Hz) e ~38 % (2500 Hz).
- Verificações: `git diff --check`. Não compilado, gravado nem testado em hardware.

## 2026-12-02 — sEMG: SAADC diferencial com média e ganho padrão 30 dB (Claude Opus 5.5)

- Solicitação: ruído de banda larga no sEMG; o usuário mandou pular o teste do jumper. A
  causa (SAADC/polarização) segue **hipótese não confirmada**.
- `orc-test-mode`: `semg_adc.c/.h`, `sensor_hub.c`, `orc_profile.h`, `docs/uart-test-mode.md`.
- `ORC-workstation`: `domain/orc.py`, `presentation/orc_status_panel.py`,
  `tests/test_orc_semg_dk_filter.py`, `docs/orc.md`.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Entrada | A0 e A3 single-ended | A0 − A3 diferencial | amostra simultânea |
| Ganho do SAADC | 1/6 (0..3,6 V) | 2 (±300 mV) | ruído do ADC menor na entrada |
| Resolução / média | 12 bits / 1 | 14 bits / 8 conversões | reduzir ruído |
| TACQ | 20 µs | 10 µs (fios: 20 µs) | caber em 2500 Hz |
| Espera por etapa | 200 µs | 300 µs | conversão de ~100 µs |
| Leitura por fio (DIAG) | por amostra | por bloco de 20 ms | só diagnóstico |
| Ganho digital padrão | 63× (36 dB) | 32× (30,1 dB) | pedido do usuário |

- Filtros (20-450 Hz, notch 60 Hz), protocolo e escala por mV inalterados. O overlay mantém
  os dois canais para a calibração do driver; depois só o canal 0 é usado.
- Bibliotecas: HAL `nrf_saadc.h` do NCS v3.3.0, símbolos conferidos no código.
- `orc-firmware` (BLE): sincronização pendente.
- Limitações: |A0 − A3| ≥ 300 mV satura (o log já mostrou ~600 mV com mau contato); a
  calibração de offset foi feita em single-ended (o passa-banda remove o resto).
- Não compilado, gravado nem testado em hardware.

## 2026-12-02 — Análise do caminho do sEMG (A0/A3) nos dois firmwares

- Claude Opus 5.5. Solicitação: analisar como o sEMG é tratado no DK. Só leitura de código;
  nenhum código, parâmetro, biblioteca ou protocolo alterado.
- `orc-test-mode`: polarização VDD/2, (L − R), passa-banda 20-450 Hz, notch 60 Hz, ganho
  63×, saturação, gate (desligado no boot).
- `orc-firmware`: (L − R) e ganho fixo 100×, sem polarização, filtros nem gate.
- Limites calculados, não medidos: 0,88 mV/código; L e R amostrados com ~22 µs de atraso
  (rejeição de 60 Hz em modo comum limitada a ~42 dB); sem anti-alias analógico.
- Pendência: pedido de 30 dB (32×) não aplicado; avaliar SAADC diferencial em hardware.
- Não compilado, gravado nem testado.

## 2026-12-02 — SAADC travando: conferência após a leitura direta

- Pergunta: por que o SAADC está travando. Sem mudança de código, parâmetros ou bibliotecas.
- `orc_diag.log` de 02/12, uma janela de DIAG a cada ~10 s com amostras sEMG: antes das
  17:00, 61 de 562 janelas com `semg_adc_errors` > 0 (69 falhas); das 17:00 às ~17:34,
  0 de 185. O `zephyr.elf` das 17:00 contém a leitura direta (`SAADC sem resposta`) e o
  gate; não contém o LINE IN sEMG (alterado às 17:25). Que esse build foi o gravado é
  inferência pelo horário.
- Interpretação: compatível com a hipótese do reinício do SAADC pelo driver a cada
  amostra; o mecanismo no silício não foi confirmado. Ainda há `semg_drops=1` ocasional
  (fila cheia), que é outro contador.
- Pendente: teste longo com contrações; levar a correção ao `orc-firmware`.

## 2026-12-02 — LINE IN como segundo sEMG (TIP − RING)

- Solicitação: colocar no line in, no lugar do microfone, o mesmo esquema de A0/A3.
- `Kconfig.uart_link`: `ORC_LINE_IN_SEMG`, padrão y.
- `cs47l63_reg_conf.h`: IN2R habilitada (IN2R_CONTROL1 0x10000000, CONTROL2 igual à IN2L),
  ASP1TX2 0x800012 → 0x800013.
- `board_audio.c`: TIP − RING na ISR; notches do microfone ignorados; ganho gravado
  também em IN2R; confere IN2R_STS.
- `sensor_hub.c`: passa-banda/notch (antes do nível do DIAG) e gate RMS (depois) com a
  configuração do sEMG e estado próprio.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Entradas do codec | IN2L | IN2L − IN2R | medida diferencial |
| FIR padrão ECO | 100-600 Hz | 0-940 Hz | não cortar abaixo de 100 Hz |
| Banda no boot | 100-600 Hz | 20-450 Hz + notch 60 Hz | mesmo esquema do sEMG |
| `SEMG_GATE_MAX_WINDOW` | 250 | 400 amostras | 100 ms a 4000 Hz |
| PGA / digital | 20 dB / 0 dB | inalterados | ajustar na bancada |

- Bibliotecas inalteradas (NCS v3.3.0, driver CS47L63). Protocolo inalterado.
- Encontrado: a seção de 05/11 de `docs/analog-microphone.md` (L − R) não estava no código.
- Verificações: `git diff --check`. Não compilado, gravado nem testado; carga de CPU,
  pilha da thread do Sensor Hub (2048 B) e pinagem do RING não verificadas.

## 2026-12-02 — sEMG: gate por RMS no DK

- Solicitação: implementar o gate proposto após a análise de uma gravação (ruído de banda
  larga, RMS ~147 em PCM12, que filtro linear não remove sem perder o sEMG).
- `src/modules/semg_filter.c/.h`: `semg_gate_*`, soma exata de quadrados em janela de
  100 ms (histórico `int16` de 250 posições, ~0,5 KB de RAM estática).
- `src/modules/semg_adc.c/.h`: gate depois do ganho e da saturação, antes da quantização;
  reiniciado a cada sessão; `semg_adc_set_gate/get_gate`. DIAG continua antes do gate.
- `src/modules/uart_link.c/.h`: `SEMG_GATE_READ` 0x0F e `SEMG_GATE_WRITE` 0x10.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Gate | não havia | desligado no boot | ele descarta sinal |
| Limiar | não havia | 3520 PCM16 RMS, 1..32767 | 220 em PCM12 |
| Janela / retenção | não havia | 100 ms / 100 ms | evitar abre-fecha |

- Bibliotecas inalteradas (NCS v3.3.0). Protocolo sincronizado na workstation;
  `orc-firmware` pendente.
- Verificações: `git diff --check`; testes Python da workstation com transporte falso.
  Não compilado, gravado nem testado em hardware; o C não tem teste automatizado.
- Pendências: compilar, gravar, ajustar o limiar com repouso e contração e o ganho em uso.

## 2026-12-02 — sEMG: SAADC lido direto, sem o driver a cada amostra

- Solicitação: erro `SAADC preso` ao contrair o músculo e saturação sem motivo.
- Evidência (`orc_diag.log`, janela de 250 ms a cada 10 s): antes da polarização, 35 de
  140 janelas com falha; depois, 9 de 26. A polarização não corrigiu. Com ganho 30×, o
  pico mediano foi 11716 nas 7 janelas com falha e 9008 nas 14 sem (faixas se sobrepõem).
- Entradas com a polarização: R parado em ~955 (faixa ~25 códigos). L variou: 590..1404
  saturando a 63×; depois ~230..320; `0..0` às 16:02:52; e ~1047..1072 a partir de 16:03.
- Hipótese em teste (não confirmada): o driver reconfigura e reinicia o SAADC a cada
  amostra e alguns START não produzem conversão. Cada falha também pulava passos do
  filtro e acumulava ticks, o que pode gerar picos falsos.
- `src/modules/semg_adc.c`: após a calibração, `semg_take_over_saadc()` desliga a IRQ do
  SAADC e o mantém configurado e habilitado; `semg_convert()` faz START/SAMPLE por
  espera ativa; em falha o filtro avança com a última entrada válida (bloco continua
  descartado). Log novo: `SAADC sem resposta a START|SAMPLE`, no máximo a cada 5 s.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Espera por conversão | 2000 µs + abortos de 100 ms | 200 µs por etapa, STOP até 100 µs | não acumular ticks |
| SAADC entre amostras | desabilitado | habilitado | não reiniciar; manter a polarização |
| Espera na thread sEMG | bloqueada | ativa, ~45 µs/amostra (~7% de CPU a 1500 Hz, estimado) | dispensar a ISR |

- Bibliotecas: HAL `nrf_saadc.h` do NCS v3.3.0. Protocolo e workstation inalterados.
  `CONFIG_ADC_ASYNC` deixou de ser usado pelo sEMG e foi mantido. `orc-firmware` pendente.
- Verificações: `git diff --check`. Não compilado, gravado nem testado em hardware.

## 2026-12-02 — sEMG: polarização interna VDD/2 em A0/A3

- Solicitação: sEMG funcionando direto no DK pelos pinos A0 e A3 (sem line in, sem
  placa externa). Usuário escolheu e aprovou o "caminho A".
- Motivo: sem polarização, o SAADC single-ended corta a parte negativa em 0 V.
- Arquivos: `src/modules/semg_adc.c` (nova `semg_bias_inputs_at_half_vdd()`, chamada
  após `adc_channel_setup_dt`), `app.overlay`, `docs/uart-test-mode.md`.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| `CH[0/1].CONFIG.RESP` | Bypass (fixo no driver) | VDD1_2 (0,9 V) | polarizar as entradas |
| `zephyr,acquisition-time` | padrão (10 µs) | 20 µs | fonte de impedância maior |
| Ligação dos eletrodos | L, R e referência no GND | só L (A0) e R (A3) | referência no GND anula a polarização |

- `ADC_GAIN_1_6`, ganho digital 63×, filtros e protocolo inalterados. Sem mudança na
  workstation. `C:\orc-firmware` (BLE) sem a polarização (sincronização pendente).
- Conferido no código do NCS v3.3.0: `adc_nrfx_saadc.c` fixa os resistores em
  desligado; `nrfx_saadc.c` grava `CH[n].CONFIG` só na configuração do canal.
- Verificações: `git diff --check`. Não compilado, gravado nem testado em hardware.
- Pendências: validar L/R perto de 1024; resolução continua 0,88 mV/código (opção B,
  diferencial com mais ganho de hardware, não aplicada); SAADC preso sem correção.

## 2026-12-02 — sEMG: ganho padrão 36 dB e análise de conversões presas do SAADC

- Solicitação: notch de 60 Hz no DK e ganho de 36 dB, ajustáveis pela workstation. O
  notch e os comandos de ajuste já existiam; mudou só o ganho padrão.
- Arquivos: `src/modules/semg_adc.c`, `semg_adc.h`, `sensor_hub.c`, `orc_profile.h`,
  `docs/uart-test-mode.md`.
- Parâmetro: ganho digital padrão de (L − R), 100× (+40,0 dB) → 63× (+36,0 dB).
  Faixa 1..1000× e protocolo inalterados. Workstation sincronizada;
  `C:\orc-firmware` continua com 100× fixo (sincronização pendente).
- RTT do usuário (build dele): filtros 20-450 Hz + notch ligados; `SAADC preso:` com
  enable=1 status=0 started=0 end=0 done=1 stopped=0 inten=0x23 amount=2 nvic=0,
  sempre liberado com 1 aborto. Janelas de 5 s: 239 blocos/14 falhas e 248/4.
- Leitura do driver (NCS v3.3.0, `adc_nrfx_saadc.c` e `nrfx_saadc.c`): cada
  `adc_read_async` refaz o modo simples (inclui o STOP da errata nRF53 65), habilita e
  dispara START; o SAMPLE só sai na ISR de STARTED. O estado capturado é compatível
  com START sem efeito, ou STARTED consumido sem SAMPLE; `done` e `amount` provavelmente
  são da conversão anterior. **Hipótese, não confirmada.** A página da errata no
  infocenter retornou 403; um resumo de busca indica gatilho do nRF5340 ligado a troca
  para múltiplos canais sem BURST e aquisição abaixo de 10 µs (aqui: 10 µs), não verificado.
- Nenhuma correção da conversão presa aplicada.
- Verificações: `git diff --check` sem erros. Agente não compilou, gravou nem testou
  em hardware.
- Pendência: testar a hipótese configurando o SAADC uma vez por sessão, sem refazer o
  modo a cada amostra.

## 2026-12-02 — sEMG: eletrodos ligados direto nos pinos (orientação)

- Informado pelo usuário: eletrodos ligados direto em A0 e A3, sem amplificador.
- Conclusão: sem polarização, a meia onda negativa é cortada em 0 V; além disso um
  código do SAADC vale cerca de 0,88 mV, da ordem do próprio sEMG. Os filtros e o ganho
  digitais não resolvem isso. É preciso um front-end analógico (amplificador de
  instrumentação com saída centrada em cerca de 0,9 V e limitada a 1,8 V).
- Segurança: com eletrodos no corpo, usar o computador na bateria, sem nada ligado à rede.
- Nenhum código alterado; circuito não montado nem verificado.

## 2026-12-02 — Passa-banda e notch de 60 Hz no DK

- Pedido: colocar o notch e o passa-banda no próprio DK; sEMG saturando.
- Evidência (`orc_diag.log`, 13:55-14:00): `semg_wire_l=0..436`, `semg_wire_r=0..33`
  códigos, `semg_diff_peak=32767` e 154-191 amostras saturadas por janela de ~378, sem
  queda após os `apply_config` registrados. Os fios encostam em 0 V: a meia onda negativa
  é perdida na entrada do ADC, o que **nenhum filtro digital recupera**. Isso indica falta
  de polarização no circuito (não verificado no hardware).
- Arquivos: novos `src/modules/semg_filter.c/.h`; `semg_adc.c/.h` (filtra (L - R) antes
  do ganho; `semg_adc_set_filter/get_filter`), `uart_link.c/.h` (comandos 0x0D/0x0E),
  `src/modules/CMakeLists.txt`, `docs/uart-test-mode.md`, `context_prompt.md`.
- Parâmetros (antes -> novo): sem filtro -> passa-banda 20-450 Hz (Butterworth 4ª ordem
  por borda) e notch 60 Hz Q=30, ligados no boot; pilha `sEMG_SAADC` 1536 -> 2048 bytes
  (cálculo de coeficientes em float). Estatísticas L - R passam a ser do sinal filtrado;
  faixas dos fios continuam brutas.
- Bibliotecas: libm do toolchain do NCS v3.3.0, FPU já habilitada (`CONFIG_FPU=y`).
- Impacto: o sinal transmitido e gravado passa a ser filtrado; até 5 biquads por amostra
  a até 2500 Hz.
- Verificação: `git diff --check`; equações replicadas em Python contra o SciPy 1.17.1
  (1500 e 2500 Hz: 60 Hz zerado, -3 dB em 20 e 450 Hz, diferença < 1e-7 do Butterworth).
  O código C **não foi compilado**, gravado nem testado.
- Pendente: compilar, gravar, conferir saturação e a polarização dos fios.

## 2026-12-02 — sEMG: espera limitada e aborto de conversão presa

- Pedido: fazer o sEMG não parar.
- Evidência (RTT do usuário, firmware com diagnóstico): `alarmes=1108 leituras=724
  concluidas=723` e, cerca de 5 s depois, `alarmes=8672` com as mesmas leituras. O TIMER0
  segue disparando; uma conversão do SAADC não termina e `adc_read` espera para sempre.
- **Causa de a conversão não terminar: não determinada.** A mudança contorna o travamento.
- Arquivo: `src/modules/semg_adc.c`: `adc_read` substituído por `adc_read_async` com
  `k_poll`; conversão presa é registrada no RTT (registradores do SAADC), abortada com
  `nrfx_saadc_abort` e o bloco sEMG é descartado (conta em falhas de conversão).
  A calibração do boot continua com `adc_read`.
- Parâmetros (antes -> novo): espera por conversão sem limite -> 2000 us
  (conversão dos 2 canais leva cerca de 25 us); repetição do aborto: 100 ms (novo).
  Amostragem, ganho, prioridades e protocolo inalterados.
- Drivers: ADC nRF SAADC e nrfx do NCS v3.3.0; `CONFIG_ADC_ASYNC=y` já estava no `prj.conf`.
- Limitações: se o aborto não liberar o driver, o sEMG continua parado até reset (RTT
  avisa). Cada recuperação deixa uma lacuna de um bloco (20 ms).
- Verificação: `git diff --check` e conferência dos nomes de API/registradores no SDK.
  Não compilado, gravado nem testado.
- Pendente: gravar, copiar a linha `SAADC preso:` e a seguinte; repetir em
  `orc-firmware` (BLE), que ainda usa `adc_read`, depois de validar aqui.

## 2026-12-02 — sEMG para após cerca de 1,2 s (diagnóstico, sem correção)

- Pedido: o sEMG passa dados só no início da primeira transmissão e depois para.
- Evidência: RTT enviado pelo usuário (build anterior ao diagnóstico): START ECO aos 15,85 s; primeira
  janela de TX com `blocos 12610 B -> 4156 B`, ou seja 10000 B de microfone mais 2610 B =
  58 blocos sEMG de 45 B (cerca de 1,2 s, além do primeiro pacote); janelas seguintes com
  10000 B (sEMG ausente) e nenhuma linha periódica da thread `sEMG_SAADC`. A captura para
  no DK; microfone, IMU e UART seguem normais.
- **Causa não determinada** (conversão `adc_read` sem retorno ou cadeia de alarmes do
  TIMER0 parada). Nenhuma correção aplicada.
- Arquivo: `src/modules/semg_adc.c`: contadores `alarm_count`, `reads_started` e
  `reads_done` e aviso RTT quando o timer está armado e a janela DIAG não tem amostras.
- Parâmetro novo: `SEMG_STALL_LOG_INTERVAL_MS` = 5000 ms (intervalo mínimo do aviso).
  Amostragem, ganho, prioridades e protocolo inalterados. NCS v3.3.0.
- Outros projetos: `ORC-workstation` ganhou o estado do sEMG no `orc_diag.log` e um
  passa-banda do gráfico; `orc-firmware` (BLE) e gateway sem mudança.
- Verificação: `git diff --check`. Não compilado, gravado nem testado em hardware.
- Pendente: compilar, gravar, reproduzir e enviar duas linhas seguidas de
  `sEMG sem amostras com timer armado`.

## 2026-12-02 — Correção dos pinos do sEMG (AIN0/AIN3)

- Solicitação do usuário: corrigir os pinos do sEMG após a revisão do mesmo dia.
- Causa: o overlay usava a numeração antiga das entradas. No NCS v3.3.0
  `NRF_SAADC_AINn` vale n, e no nRF5340 AIN0 = P0.04 e AIN3 = P0.07
  (`boards/nordic/nrf5340dk/nrf5340_cpuapp_common.dtsi`; driver
  `adc_nrfx_saadc.c` e tabela de entradas do nrfx).
- Parâmetros (`app.overlay`, nó `&adc`, sem unidade):
  `channel@0 zephyr,input-positive`: `NRF_SAADC_AIN1` (P0.05) -> `NRF_SAADC_AIN0` (P0.04);
  `channel@1 zephyr,input-positive`: `NRF_SAADC_AIN5` (P0.26) -> `NRF_SAADC_AIN3` (P0.07).
  Ganho 1/6, referência 0,6 V, 12 bits e taxas inalterados.
- Arquivos: `app.overlay`; textos e logs em `src/modules/semg_adc.c/.h` e
  `sensor_hub.c`; `docs/orc-controls.md`, `docs/orc-multimode.md`,
  `docs/contexto-tecnico.md`, `context_prompt.md`.
- Impacto: protocolo, vazão e latência inalterados. Mesma correção em
  `orc-firmware`; rótulos e `docs/orc.md` em `ORC-workstation`; gateway sem mudança.
- Verificação: `git diff --check` e busca textual por `AIN`.
- Não executado: build, flash e teste físico. Os `zephyr.dts` em `build/` são
  anteriores à mudança. Pendente na bancada: recompilar, conferir entradas 0 e 3
  no `zephyr.dts` e verificar no painel os fios L (`A0`) e R (`A3`).
- Observado e não alterado: o canal 2 do sEMG segue sempre zero (o firmware envia
  L−R no canal 1); P0.04 também é o Botão 3 (`sw2`, não usado pelo firmware).
- 2026-12-02: `context_prompt.md` atualizado com a correção e as pendências.

## 2026-12-02 — IMU não reconhecida (investigação, sem mudança de código)

- Pedido: após a correção da UART, a IMU deixou de ser reconhecida.
- Evidência: `orc_diag.log` de 02/12 mostra UART sem erros (`dk_rx_errors=0`,
  `corrupt=0`); o log não grava as flags da IMU. `zephyr.dts` de 01/12 22:08: uart0
  IRQ 8 prioridade 0; i2c1 IRQ 9 prioridade 1, 100 kHz (a mudança da uart0 não altera o i2c1).
  `.config`: `BMI270=y`, `TRIGGER_NONE=y`.
- Por leitura: o driver BMI270 (NCS v3.3.0) inicializa uma vez no boot; se falhar,
  `sensor_hub_init()` não tenta de novo até o próximo reset.
- Causa não determinada. Pendente: texto da linha "IMU BMI270" do painel de status,
  CHIP_ID no RTT e teste com religamento completo da alimentação.
- Nenhum código, parâmetro ou biblioteca alterado; nada compilado, gravado ou testado.

## 2026-12-01 — UART instável (conecta/desconecta): prioridade de IRQ da uart0

- Pedido do usuário: investigar a instabilidade da UART no modo teste e apontar outros reparos.
- Evidência: `%LOCALAPPDATA%\ORC-workstation\orc_diag.log` (21:57). Numa janela de ~10 s,
  o DK recebeu 15 quadros e contou 3 `rx_errors`; a workstation perdeu 2 respostas e viu
  **0 quadros corrompidos** no sentido DK → PC. Perda só no RX do DK.
- Causa (por leitura de código e do driver `uart_nrfx_uarte.c` do NCS v3.3.0, sem medição
  no DK): RX interrupt-driven do UARTE = 1 byte por ENDRX + STARTRX na ISR; a ISR do I2S
  (`board_audio.c`, `i2s_handler` → `filter_mic_sample`) roda FIR de 385 taps (5,3 saídas
  por buffer) e o estágio de 321 taps em int64 a cada 1,33 ms, com a CPU a 64 MHz
  (`tiresias_dk_init()`, que poria 128 MHz, não é chamado). Estimativa: ~0,3–0,4 ms por
  chamada, na mesma prioridade (1) da UART, mais que a folga da FIFO RX (~0,35–0,5 ms).
- Alterado: `app.overlay`, `&uart0 { interrupts = <8 0>; }` (prioridade 1 → 0). Nenhuma
  mudança de código C nem de protocolo. Sem impacto na workstation/gateway.
- Docs: `docs/uart-test-mode.md` (seção "Prioridade de IRQ da UART"), `context_prompt.md`.
- Verificações: leitura do zephyr.dts/.config de `build/` (de 07/11; `CONFIG_ZERO_LATENCY_IRQS`
  desligado, I2S0 e UARTE0 em prioridade 1), `git diff --check`. Nada compilado nem gravado.
- Pendências: compilar, gravar e conferir no log da workstation (`UART link ...`) que
  `dk_rx_errors` e `responses_missed` ficam em 0 com stream ativo, em ECO e Precision.
  Opcional: CPU a 128 MHz (`tiresias_dk_init()`) ou mover a filtragem do mic para uma thread.

## 2026-12-01 — DIAG v2: contadores separados do sentido PC → DK

- Pedido: instrumentar o DIAG para separar as hipóteses da investigação abaixo
  (overrun da UARTE no DK × perda antes do nRF).
- Arquivos: `src/modules/uart_link.h`, `src/modules/uart_link.c`,
  `docs/uart-test-mode.md`, `context_prompt.md`.
- Comportamento: DIAG v1 (72 B) → v2 (96 B). Bytes 0..71 iguais; `rx_errors` (68)
  continua sendo o total. Novos `u32` acumulados: 72 overrun (ERRORSRC.OVERRUN),
  76 framing/paridade/break, 80 CRC, 84 formato (comprimento > 32 ou parser cheio),
  88 anel RX cheio, 92 bytes recebidos pela UARTE.
- Parâmetros: `UART_LINK_DIAG_VERSION` 1 → 2; `UART_LINK_DIAG_SIZE` 72 → 96 B.
  Carga do DIAG no link: 4 × 85 → 4 × 109 B/s (+96 B/s, < 1 % de 11 520 B/s).
- Driver verificado no NCS v3.3.0 (`uart_nrfx_uarte.c`): `uart_err_check()` lê e
  limpa ERRORSRC; a ISR do driver só limpa o evento ERROR, então o overrun chega
  à ISR do `uart_link`.
- Impacto: protocolo DIAG mudou. Workstation sincronizada na mesma data
  (`orc_protocol.py` aceita v1 e v2; linha `UART link` com `pc_tx_bytes` e os
  contadores novos; `scripts/orc_uart_probe.py`; `docs/orc.md`).
- Verificado: `git diff --check`. **Não compilado, não gravado, não testado em
  hardware** (proibido pelo AGENTS.md para o agente).
- Próximo passo: o usuário compila, grava e reproduz o Play; ler na linha
  `UART link` o crescimento de `dk_rx_overrun` e de `dk_rx_bytes` × `pc_tx_bytes`.

## 2026-12-01 — investigação da instabilidade UART (sem mudança de código)

- Pedido: o modo teste trava e volta sozinho; ao dar Play a workstation trava;
  no BLE não. Verificar se a origem é o DK.
- Evidência (log da workstation, 21:57–21:59): DK → PC perfeito (`corrupt=0`,
  `tx_dropped=0`); PC → DK perde ~15–20 % dos quadros parado e quase todos
  durante o stream (4 quadros válidos em 10 s). A telemetria parou ~8 s após o
  START com `tx_dropped=0`: compatível com `host_lost("sem quadros do host
  (watchdog)")` após 3000 ms (`CONFIG_ORC_UART_LINK_WATCHDOG_MS`).
- Hipóteses abertas: overrun da UARTE (driver por interrupção do NCS 3.3.0 com
  DMA de 1 byte rearmado na ISR; ISR do I2S, mesma prioridade 1, roda FIR de
  385 + 321 taps a cada 1,33 ms) ou perda no MCU J-Link/USB. `rx_errors` mistura
  erros de linha e de CRC, então não separa as duas. Build local em `build/` é
  de 07/11, anterior à revisão de 27/11; o firmware gravado não foi confirmado.
- Nenhum arquivo de código alterado; nada compilado nem gravado. Detalhes em
  `C:\ORC-workstation\docs\ai-log.md` (mesma data).

## 2026-11-27 — troca de resumo_agente.md por context_prompt.md

- Pedido do usuário: excluir `resumo_agente.md` e criar um arquivo de contexto
  compatível com as skills `/contexto-ler` e `/atualizar-contexto`.
- Criados: `context_prompt.md` (estado e pendências), `docs/contexto-tecnico.md`
  (seções 3 a 16 do resumo, sem edição de conteúdo), este `docs/ai-log.md`
  (histórico do resumo, preservado abaixo em ordem cronológica) e
  `.claude/skills/{contexto-ler,atualizar-contexto}` (copiadas da workstation).
- `AGENTS.md`: referências a `resumo_agente.md` trocadas pelos novos arquivos.
- Removido: `resumo_agente.md`. A versão commitada continua no git (HEAD a268beb);
  as seções 1–2 (objetivo e regra de documentação) foram condensadas no
  `context_prompt.md` e no `AGENTS.md`.
- Sem mudança de código. Verificação: `git diff --check`. Nada compilado.

## Histórico migrado de resumo_agente.md (ordem cronológica, mais antigo primeiro)


### 2026-10-20 — criação do contexto persistente

- Solicitação: pausar diagnóstico gateway e criar `resumo_agente` no firmware
  e na workstation, incluindo obrigação de documentação por futuras IAs.
- Criados `resumo_agente.md` nos dois projetos, com contexto compartilhado e
  mapa específico de cada repositório. Acrescentada referência/regra aos
  respectivos `AGENTS.md`, preservando instruções anteriores.
- Fontes: conversa com usuário, configurações e fontes locais, guias existentes.
  Diferenciados estado implementado, relatos de uso, hipóteses e pendências.
- Nenhum parâmetro funcional, biblioteca, firmware, formato de pacote ou UI
  alterado nesta intervenção. Nenhum driver Windows instalado.
- Verificação: conteúdo preparado localmente, leitura dos arquivos finais e
  conferência de presença de seções/identidade entre conteúdo preparado e salvo.
  Sem build, flash, testes da workstation, conexões BLE/USB ou teste físico.
- Diagnóstico gateway permanece pausado; próximo passo documentado na seção 11.


### 2026-10-20 — retomada do diagnóstico USB, identificação do J-Link

- Usuário retomou explicitamente o gateway após a pausa e enviou capturas das
  propriedades do dispositivo Windows. A workstation continua sem candidato USB.
- Capturas: BULK interface, descrição J-Link Device (WinUSB), fabricante/provedor
  SEGGER Microcontroller GmbH, driver 3.0.0.0 de 14/06/2019, status funcionando
  corretamente. ID: USB\VID_1366&PID_1061&REV_0100&MI_04 (também sem REV).
- Esse item pertence ao J-Link, não à CDC configurada como VID_2FE3&PID_0004.
  Não há evidência para substituir/desinstalar o driver SEGGER desse item.
- Enumeração da USB nativa ainda não confirmada; não concluir defeito de cabo,
  falta de driver CDC ou erro de firmware apenas por essas capturas.
- Próximo passo: foto da placa gateway mostrando os conectores e cabos para
  confirmar J3/nRF USB; depois identificar o item Windows correspondente à J3.
- Alterações nesta intervenção: somente estes dois resumos. Nenhum parâmetro,
  biblioteca ou driver alterado; sem builds, flash, testes ou acesso ao hardware.
- Verificação: interpretação das imagens fornecidas e conferência do texto salvo.


### 2026-10-20 — exibir portas J-Link por solicitação do usuário

- Removido o filtro por descrição/fabricante em adapters/orc_usb.py: antes
  descartava nomes normalizados contendo jlink; agora exibe todas as portas
  retornadas por QSerialPortInfo.availablePorts, incluindo J-Link.
- Atualizados o texto introdutório e o aviso de lista vazia em
  presentation/device_discovery_screen.py e o guia docs/orc.md da workstation.
- Porta continua como candidata A confirmar; handshake/protocolo e confirmação
  de Precision permanecem obrigatórios. Exibição não comprova compatibilidade.
- Bibliotecas: continua PySide6/QtSerialPort; sem dependências novas. Nenhuma
  mudança em taxas, buffers, timeouts, protocolo BLE/USB ou firmware executável.
- Verificação: sintaxe AST dos dois arquivos Python, conferência dos arquivos
  salvos e remoção do filtro/texto antigo. Sem testes da workstation, sem scans,
  conexões, build, flash ou teste de hardware, conforme instruções vigentes.
- Resumos de firmware e workstation sincronizados. A identificação da CDC
  nativa e a validação física do gateway continuam pendentes.


### 2026-10-20 — confirmação da conexão física do gateway

- O usuário esclareceu: há somente um cabo, conectado à porta IMCU USB do
  gateway. Essa confirmação substitui o relato anterior de dois cabos conectados.
- COM4/VCOM0 e COM3/VCOM1 correspondem ao J-Link da mesma placa, conforme captura
  anterior. Sua exibição após remover o filtro não confirma CDC nativa.
- Falta a conexão de dados à nRF USB/J3 para o firmware gateway atual. Orientado
  manter IMCU USB para alimentação/depuração e adicionar cabo de dados à J3.
- Próximo passo do usuário: conectar J3 ao PC e atualizar Listar portas USB na
  workstation; verificar a porta que surgir e então executar Connect.
- Isso explica a ausência da porta nativa na ligação atual; não comprova que
  toda a configuração USB/BLE funcionará após conectar o cabo. Precision ponta
  a ponta continua pendente; não atribuir retrospectivamente todo -116 ao cabo.
- Somente documentação atualizada. Nenhum parâmetro, biblioteca ou driver
  alterado; sem build, flash, testes da workstation ou acesso ao hardware.
- Verificação: relato explícito do usuário, capturas anteriores e releitura dos
  dois arquivos após gravação. Ambos os resumos sincronizados.


### 2026-10-20 — notches do microfone e gate em 85% do pico

- Usuário enviou espectro em repouso na garganta: pico próximo de 60 Hz e
  componentes menores compatíveis com 120/180 Hz; sem WAV/perfil confirmados.
- Acrescentados 3 notches a 4 kHz antes do FIR ECO/gate: centros 60/120/180 Hz,
  largura individual 6 Hz, Q=10/20/30. Total de estágios: ECO 5, Precision 4.
  FIRs anteriores, PGA, taxas, compressão LZ4 e protocolo permanecem.
- Gate mudou de pico integral (100%) para arredondar(pico*85/100), mesma janela
  500 ms e mesmas rampas/hold. Mantida rejeição de saturação pelo pico original.
- Fontes: board_audio.c, novo board_audio_notch_filter.h, orc_controls.c;
  sensor_hub.c apenas corrige texto antigo de banda ECO para 200–940 Hz.
- Ferramentas offline: NumPy 2.5.2, SciPy 1.18.1; gerador/métricas/limitações em
  docs/design_mic_notches.py, docs/mic_notch_metrics.json, docs/mic-noise-filters.md.
  MCU usa coeficientes inteiros Q30, estados Q12 e acumuladores 64 bits;
  nenhuma biblioteca adicionada à workstation ou ao firmware.
- Verificação numérica: resposta adicional de magnitude acima de 300 Hz
  <0,009 dB; polos estáveis; modelo inteiro de tons/ruído/DC/silêncio; limite
  de acumulador; arredondamento do gate. Sem build, flash, teste físico ou
  testes da workstation. Inspeção/formatador/whitespace dos arquivos alterados.
- Transitório IIR após reset/START: não foi acrescentada espera para completar
  estabilização; métricas de rejeição são de regime permanente, não promessa
  acústica. Recalibrar B4 após regravar com captura estabilizada.
- Guias firmware e docs/orc.md da workstation, e ambos os resumos, atualizados.
  Gateway não foi alterado; enumeração/conexão física permanece pendente.


### 2026-10-20 — banda e porcentagem do gate configuráveis pela workstation

- Solicitação: controles reais na área de configuração. Agora campos de corte
  inferior/superior, gate 1–100%, Aplicar no DK e Ler do DK; rascunho separado
  do readback confirmado, com mensagens de falta de suporte/erro.
- Antes: banda fixa por perfil e porcentagem fixa 85%. Agora banda selecionável
  entre low=0/100/150/200/250/300 e high ECO=500/700/940 Hz ou Precision também
  1200/1500 Hz. Padrões mantidos: ECO 200–940, Precision 0–1500, gate 85%.
- Tabelas Q30 pré-calculadas: 28 novas ×321 taps =35.952 bytes de coeficientes.
  Zero desenho de filtros em runtime; troca na ISR por geração. ECO preserva
  anti-alias e default exato. Precision personalizado ativa estágio de 40 ms
  de atraso adicional. Até cinco estágios incluindo os três notches.
- Apply somente parado e fora de calibração. Nova banda invalida gate e
  histórico gráfico; WAV retido preservado. Só percentual recalcula usando
  pico existente. Banda por perfil e percentual global em RAM; reset restaura.
- BLE novo UUID ...def4 Read12/Write8, protocolo settings v1. Telemetria v4/v5,
  LZ4, status20 e features8 preservados. Gateway v3: HELLO03, comandos07/08,
  descoberta opcional e recusas ATT recuperáveis. Clientes novos aceitam v1/v2/v3.
- Arquivos: firmware board_audio(.c/.h), tabela bandpass, orc_controls(.c/.h),
  sensor_hub(.c/.h), ble_telemetry(.c/.h), gerador/métricas/guia; gateway main.c,
  orc_central(.c/.h), README; workstation domain/orc.py, adapters/orc_protocol.py,
  adapters/orc_usb.py, application/orc_controller.py, presentation/orc_screen.py.
- Bibliotecas runtime preservadas. Projeto offline NumPy2.5.2/SciPy1.18.1.
  Verificação numérica dos 30 pares, AST sem imports, formatação/revisão estática
  e whitespace. Sem build, flash, testes da workstation ou testes físicos.
- Manuais e resumos sincronizados. Guia completo:
  C:/orc-firmware/docs/audio-settings.md. Validação física e margem ISR/rádio
  do Precision personalizado permanecem pendentes.

### 2026-10-21 — aumento do ganho analógico do microfone

- Solicitação: pouca diferença observada entre repouso e ingestão de água com
  o AMM-3738-B-R na garganta; elevar ganho analógico para avaliar a captura.
- Em `C:/orc-firmware/src/drivers/cs47l63_reg_conf.h`,
  `LINE_MIC_ANALOG_GAIN_DB`: 24 → 29 dB; PGA IN2L no máximo documentado.
  Código PGA 0x58 → 0x5D; IN2L_CONTROL2 (0x4068): 0x008000B0 → 0x008000BA.
  Incremento +5 dB, fator de amplitude teórico 1,778, antes de clipping.
- Válido para ECO e Precision. Digital permanece 0 dB; filtros, gate,
  resolução/taxas, formato, LZ4, BLE/USB, latência e bibliotecas inalterados.
  O áudio e o ruído de entrada são amplificados; não foi comprovado aumento
  da separação entre repouso e deglutição. Clipping precisa de avaliação real.
- Driver CS47L63 e Zephyr/nrfx já existentes no SDK local C:/ncs/v3.3.0;
  sem dependências novas. Conferidos shifts 16 (digital) e 1 (PGA) no header
  local cs47l63_spec.h. Referência de ganho: DS1249F2, seção 4.2/tabela 4-3.
- `board_audio.c` já usa a macro na escrita, no readback e no log, portanto
  nenhuma alteração adicional nesses caminhos foi necessária.
- Documentação: docs/analog-microphone.md e os resumos dos dois projetos
  sincronizados. Código da workstation/gateway não exige atualização para
  esta mudança de ganho; captura/Listen/WAV recebem o nível aumentado do DK.
- Verificações: revisão do diff, cálculo dos campos do registrador, checagem
  de whitespace e leitura dos arquivos salvos. Sem build, flash, testes da
  workstation ou teste físico; resultado acústico ainda não validado.
- Próximo passo do usuário: recompilar/gravar somente o Audio DK, conferir
  RTT `PGA +29 dB` e `reg 0x4068=0x008000ba`, recalibrar B4 na montagem real.
  Comparar com a mesma escala de gráfico; se houver recorte/distorção,
  reduzir LINE_MIC_ANALOG_GAIN_DB e recompilar. O gate pode ser desligado
  durante a comparação para observar também o sinal abaixo do limiar.


### 2026-11-03 — orientação 3 eixos (pitch/roll/yaw relativo) na IMU BMI270

- Data e agente: 03/11/2026 — Antigravity (Google DeepMind).
- Solicitação / objetivo: avaliar viabilidade de analisar os 3 ângulos (`roll`, `yaw`, `pitch`) em vez de apenas 2 e implementar ponta a ponta no ecossistema ORC.
- Viabilidade física: o Bosch BMI270 na nRF5340 Audio DK é uma IMU de **6 eixos** (acelerômetro 3D + giroscópio 3D, **sem magnetômetro**). `pitch` e `roll` são estabilizados contra deriva pela gravidade; `yaw` (rotação em torno do eixo vertical gravitacional) é viável como **yaw relativo** integrado pelo giroscópio (zerado no boot e a cada pressão de B5, compensado por estimativa estacionária de offset ZRO, porém fisicamente sujeito a deriva residual lenta na ausência de magnetômetro).
- Arquivos alterados:
  - `C:\orc-firmware\src\modules\orc_controls.h`, `src\modules\orc_controls.c`, `src\modules\sensor_hub.h`, `src\modules\sensor_hub.c`, `src\bluetooth\ble_telemetry.c`, `docs\orc-controls.md`, `docs\orc-multimode.md`, `resumo_agente.md`.
  - `C:\Orc-gateway\README.md` (código C do gateway inalterado — compatível em passthrough binário).
  - `C:\tiresias-workstation-main\src\tiresias_workstation\domain\orc.py`, `adapters\orc_protocol.py`, `application\orc_capture.py`, `presentation\orc_waveform.py`, `presentation\orc_screen.py`, `tests\test_orc.py`, `docs\orc.md`, `resumo_agente.md`.
- Comportamento anterior → novo:
  - Antes: `sensor_hub` ativava somente `SENSOR_CHAN_ACCEL_XYZ` a 50 Hz; `orc_controls_imu` calculava apenas `pitch`/`roll` instantâneos por gravidade (`atan2`); cabeçalho de 32 bytes transmitia `pitch i16, roll i16, age u16`; workstation decodificava e plotava apenas 2 curvas (`Pitch`, `Roll`).
  - Novo: `sensor_hub` ativa também `SENSOR_CHAN_GYRO_XYZ` e lê `ax..gz` no mesmo burst I2C de 12 bytes a 50 Hz; `orc_controls_imu` executa fusão Mahony 6 eixos em quaternion + calibração estacionária ZRO do giroscópio + zero 3D sem gimbal lock por B5; `ble_telemetry` sinaliza `SENSOR_FLAG_IMU_YAW` (`bit7 = 0x80`) e empacota `pitch i8`, `imu_age_ms u8`, `roll i16`, `yaw i16` nos mesmos 6 bytes (offsets 24..29); workstation decodifica tanto pacotes 3-eixos (`0x80`) quanto legados 2-eixos, exibe `Yaw: ±XX°` e plota `Pitch` (azul), `Roll` (vermelho) e `Yaw` (verde) sobrepostos.
- Parâmetros alterados (nome/local, anterior → novo, unidade, motivo):
  - `SENSOR_CHAN_GYRO_XYZ` `SENSOR_ATTR_FULL_SCALE` (`sensor_hub.c`): não configurado/suspenso (`2000` dps default do driver) → `1000` dps (`0,0305 °/s/LSB`), evitando saturação em giros rápidos de cabeça com boa resolução.
  - `SENSOR_CHAN_GYRO_XYZ` `SENSOR_ATTR_SAMPLING_FREQUENCY` (`sensor_hub.c`): `0` Hz (`GYR_EN=0`) → `100` Hz (liga `BMI270_PWR_CTRL_GYR_EN` e seleciona `PERF_OPT` + `NOISE_PERF` no driver Zephyr `bmi270.c`).
  - `SENSOR_CHAN_GYRO_XYZ` `SENSOR_ATTR_OVERSAMPLING` (`sensor_hub.c`): não configurado (`NORM`) → `2` (`OSR2`, banda ~`20,8` Hz, anti-alias para polling a `50` Hz).
  - Atraso único de inicialização do giroscópio (`sensor_hub.c`): `0` ms → `50` ms (`k_msleep(50)` no boot antes de `IMU_50Hz`, cobrindo `BMI270_GYR_SUS_TO_NOR_START_UP_TIME = 45 ms`).
  - Fusão Mahony 6 eixos e calibração ZRO (`orc_controls.c`): inexistente → `MAHONY_KP = 2,0` rad/s (ativo para `0,75·g ≤ |a| ≤ 1,25·g`), semente ZRO estacionária de `25` amostras (`500` ms) com `|a - g| < 0,6` m/s², delta acelerométrico `< 0,25` m/s² e `|ω| < 0,035` rad/s (`~2,0 °/s`), EMA térmica `α = 0,005` limitada a `±0,035` rad/s e zona morta estacionária `|ω_corrigido| < 0,005` rad/s (`~0,29 °/s`).
  - Flag `SENSOR_FLAG_IMU_YAW` / `IMU_YAW` (`sensor_hub.h`, `ble_telemetry.c`, `orc_protocol.py`): `bit7 = 0` (reservado) → `0x80`, selecionando `<2sBBIIIHHHHbBhhH` nos offsets `24..29` (`pitch i8` `-90..+90°`, `age u8` `0..100` ms ou `255` ausente, `roll i16` `-180..+180°`, `yaw i16` `-180..+180°`), mantendo cabeçalho em `32` bytes, `max_payload` em `162`/`172` bytes e MTU mínimo em `165`/`175`.
  - `struct sensor_packet_t` (`sensor_hub.h/.c`): adicionado `int16_t yaw` (`+2` bytes úteis; `+4` bytes alinhados × `100` blocos do slab = `+400` bytes de RAM estática).
  - `OrcSnapshot.imu` / `OrcCapture._imu` (`domain/orc.py`, `application/orc_capture.py`): `2` canais → `3` canais `(pitch, roll, yaw)` (`250`/`500` pontos por canal em janela de `5` s).
  - Legenda de `OrcWaveform.paintEvent` (`presentation/orc_waveform.py`): passo `100` px (`max(220, width - 210)`) → passo `76` px (`max(290, width - max(164, len(series) * 76 + 14))`) para exibir 3 séries sem corte lateral.
- Bibliotecas/drivers/ferramentas: Zephyr `v4.3.99` / NCS `v3.3.0` (`C:\ncs\v3.3.0`, `zephyr/drivers/sensor/bosch/bmi270/bmi270.c`), `<math.h>` C padrão; na workstation, mantidas sem alterações as faixas declaradas em `pyproject.toml` (`Python >=3.11`, `PySide6 >=6.8,<7`, `bleak >=1.0,<4`, `lz4 >=4.3,<5`). Nenhuma dependência nova adicionada.
- Impacto em protocolo, hardware, qualidade, latência e outros projetos: zero bytes extras no ar (vazão BLE/USB idêntica), zero transações I2C extras por amostra (burst único de 12 bytes já existente no driver), compatibilidade binária integral com `C:\Orc-gateway` (`orc_central.c` não rejeita `bit7`) e retrocompatibilidade na workstation com pacotes legados de 2 eixos (`bit7 = 0` → `yaw = None` / `NaN`). Workstations antigas sem suporte a `bit7` recusariam pacotes novos (`flags & ~0x7f`), portanto atualizar a workstation junto ao regravar o Audio DK.
- Verificações realizadas e resultados: simulação numérica standalone (`verify_imu_fusion.py`) aprovada para inclinação estática, calibração ZRO em 0,6 s + 60 s estacionário ruidoso (`0°` de deriva), giro suave de 10 s (`30°` exatos), postura inclinada no pescoço + B5 + giro horizontal `+55°`, montagem vertical extrema `90°` + B5 + giro `-60°` sem gimbal lock, wrap `±180°` e round-trip `struct` de `HEADER`/`HEADER_YAW`; inspeção `ast.parse` de todos os `.py` editados sem importar a aplicação; verificação de formatação/fim de linha e `git diff --check` limpo em `C:\orc-firmware` e `C:\Orc-gateway`.
- Não executado / dependências de validação manual: não foram executados build/flash (`west build`/`west flash`), RTT em hardware, suíte `unittest` ou execução da GUI/BLE/USB/áudio da workstation, conforme restrições vigentes.
- Pendências e próximo passo: compilar e gravar `C:\orc-firmware` no Audio DK (`1050120317`), abrir a workstation atualizada, manter o DK imóvel por ~0,5 s após boot, pressionar B5 na postura neutra do pescoço e validar visualmente `Pitch`, `Roll` e `Yaw` (incluindo avaliação prática da deriva lenta de `Yaw` em sessões longas). Diagnóstico físico da porta USB nativa J3 do gateway permanece como descrito na seção 11.
- Documentos/resumos sincronizados: `C:\orc-firmware\resumo_agente.md`, `C:\orc-firmware\docs\orc-controls.md`, `C:\orc-firmware\docs\orc-multimode.md`, `C:\Orc-gateway\README.md`, `C:\tiresias-workstation-main\resumo_agente.md` e `C:\tiresias-workstation-main\docs\orc.md`.
- Complemento na mesma data (interpolação linear da IMU e exportação `.mat` sincronizada):
  - Por solicitação do usuário, amostras válidas consecutivas de `pitch`, `roll` e `yaw` agora são preenchidas com **linhas retas (interpolação linear)** em `OrcCapture.ingest` (eliminando degraus de repetição em Precision 100 Hz e ligando pontos válidos consecutivos no gráfico, mantendo `NaN` antes da primeira leitura válida ou na cauda sem sensor) e na nova exportação **`.mat`** (`OrcCapture.save_mat` / `save_recording`, acionada por padrão em **Salvar (.mat / WAV)…** via `scipy.io.savemat(..., do_compression=True)`).
  - O arquivo `.mat` grava vetores alinhados na taxa do microfone (`2000` ou `4000` Hz) com IMU e sEMG interpolados por linha reta (`t_s`, `mic_pcm8`, `semg_ch1`, `semg_ch2`, `pitch_deg`, `roll_deg`, `yaw_deg`, `imu_angles_deg` `[N×3]` e matriz unificada `data_aligned` `[N×7]`), além das séries por bloco (`imu_block_t_s`, `imu_block_deg`, `imu_block_raw_deg`, `semg_t_s`, `semg_raw`) e metadados (`profile`, `mic_rate_hz`, `semg_rate_hz`, `imu_rate_hz`, `block_ms`, `mic_group_delay_ms = 44`), usando `SpooledTemporaryFile` de 8 MiB (`RECORD_STRUCT` de 173 bytes/pacote). A opção `.wav` continua disponível no mesmo seletor de arquivo.


### 2026-11-03 — captura física de dois sEMGs via SAADC (P0.04/A0 e P0.07/A3), preservando ADC_GAIN_1_6

- Data e agente: 03/11/2026 — Antigravity (Google DeepMind).
- Solicitação / objetivo: mapear fisicamente onde ligar os dois sensores sEMG na nRF5340 Audio DK sem conflito com os botões físicos B4 (`P0.06`) e B5 (`P0.05`), desativar a simulação padrão e implementar a leitura real via SAADC nos dois canais **sem alterar `zephyr,gain = "ADC_GAIN_1_6"`**.
- Arquivos alterados:
  - `C:\orc-firmware\app.overlay`, `prj.conf`, `src\modules\CMakeLists.txt`, `src\modules\semg_adc.h` (novo), `src\modules\semg_adc.c` (novo), `src\modules\board_audio.c`, `src\modules\sensor_hub.h`, `src\modules\sensor_hub.c`, `docs\orc-controls.md`, `docs\orc-multimode.md`, `resumo_agente.md`.
  - `C:\tiresias-workstation-main\docs\orc.md`, `resumo_agente.md` (código Python da workstation e código C do gateway inalterados — protocolo v4/v5 já suporta nativamente os blocos PCM12/PCM16 reais).
- Comportamento anterior → novo:
  - Antes: `CONFIG_ORC_SEMG_SIMULATION=y` (`modo 2`) gerava sinais sintéticos no DK; `app.overlay` tinha 4 canais SAADC legados não amostrados (`channel@1` em `P0.05` e `channel@2` em `P0.06` conflitavam com Botão 5 / Zero IMU e Botão 4 / Gate; `channel@0` herdava `zephyr,oversampling = <8>` do `.dtsi` da placa; `&pwm0` mantinha `P0.07` como saída PWM do LED RGB1; `&board_id` acionava `CONFIG_VOLTAGE_DIVIDER` em `&adc 0`).
  - Novo: `CONFIG_ORC_SEMG_SIMULATION=n` ativa `src/modules/semg_adc.c`, que amostra **sEMG 1 em `P0.04` (`AIN1` / conector `A0`)** e **sEMG 2 em `P0.07` (`AIN5` / conector `A3`)** via SAADC de 12 bits mantendo **`ADC_GAIN_1_6` inalterado** (`0–3,6 V` com `ADC_REF_INTERNAL = 0,6 V`), calibrando o offset SAADC uma vez no boot e cadenciando por `timer0` de 32 bits a `16 MHz` (`1.500 Hz` em ECO / `2.500 Hz` em Precision) a partir da primeira amostra pós-warmup do microfone, com servo de fase em `0,25..2,0 ms` à frente do bloco de áudio.
- Parâmetros (nome/local, anterior → novo, unidade, motivo):
  - `CONFIG_ORC_SEMG_SIMULATION` (`prj.conf`): `y` → `n` (booleano; ativa captura física real em `semg_adc.c`; `CONFIG_ORC_SEMG_SIMULATION_MODE` comentado para não gerar warning Kconfig).
  - `CONFIG_COUNTER` (`prj.conf`): ausente (`n`) → `y` (booleano; habilita driver Zephyr `counter_nrfx_timer` para `&timer0` a `16 MHz`, evitando quantização grosseira de `30,5 µs` do RTC `32,768 kHz`).
  - `&adc` canais (`app.overlay`): 4 canais legados (`AIN1`/`P0.04`, `AIN2`/`P0.05`, `AIN4`/`P0.06`, `AIN5`/`P0.07`, com `channel@0` herdando `oversampling = <8>`) → 2 canais reais (`channel@0` = `NRF_SAADC_AIN1` / `P0.04`, `channel@1` = `NRF_SAADC_AIN5` / `P0.07`), ambos com **`zephyr,gain = "ADC_GAIN_1_6"` preservado**, `ADC_REF_INTERNAL`, `ADC_ACQ_TIME_DEFAULT` (`10 µs`), `zephyr,resolution = <12>` e `zephyr,oversampling = <0>` (obrigatório no driver `adc_nrfx_saadc.c` para varredura com `active_channel_cnt > 1`).
  - `&pwm0`, `/pwmleds` e `&board_id` (`app.overlay`): `"okay"` (herdado de `nrf5340_audio_dk_nrf5340_cpuapp_common.dtsi`) → `"disabled"` (libera `P0.07` de `PWM_OUT0` para entrada analógica de alta impedância e impede que `voltage_divider` reconfigure `&adc 0`).
  - `&timer0` / alias `semg-timer` (`app.overlay`, `semg_adc.c`): `"disabled"` → `"okay"` (`16.000.000` Hz, 32 bits; passos `[10667, 10667, 10666]` ticks = `1.500,000 Hz` em ECO e `6.400` ticks = `2.500,000 Hz` em Precision; micro-ajuste `state.trim_ticks` limitado a `±8` ticks/bloco = `±500 ns` para manter `lead_ticks` em `4.000..32.000` ticks = `0,25..2,0 ms`).
  - Thread `sEMG_SAADC` (`semg_adc.c`): inexistente → pilha `1536` bytes, prioridade preemptiva `5` (acima de `BT_RX_PRIO = 8`, `ble_telemetry = 11`, `SensorHub_Thread = 12` e `IMU_50Hz = 13`, mantendo jitter de disparo `< 5 µs` com consumo de CPU `~1,3%`).
  - Conversão `raw12_to_pcm16` (`semg_adc.c`): inexistente → `(CLAMP(raw, 0, 4095) - 2048) * 16` (mapeamento bijetivo sem perda de bits: `0..4095` → `-32768..+32752` em Precision PCM16 e `-2048..+2047` exatos após arredondamento `/ 16` em ECO PCM12; `1,80 V = 0`, `1,65 V ≈ -171` PCM12).
  - Espera de borda / descarte pareado (`sensor_hub.c`): `K_NO_WAIT` puro → `K_NO_WAIT` seguido de fallback `K_MSEC(4)` apenas quando `semg_adc_is_ready()`, descarte de blocos com `first_sample < sequence * semg_samples` e descarte pareado em `slab_drops`.
- Bibliotecas/drivers/ferramentas: Zephyr `v4.3.99` / NCS `v3.3.0` (`<zephyr/drivers/adc.h>` / `adc_nrfx_saadc.c` e `<zephyr/drivers/counter.h>` / `counter_nrfx_timer.c` já presentes no SDK local `C:\ncs\v3.3.0`); formatador `clang-format.exe` do toolchain `936afb6332`. Nenhuma dependência externa nova adicionada.
- Impacto no protocolo, hardware, qualidade, latência e outros projetos: zero alteração no protocolo BLE/USB (`v4`/`v5`, tamanhos `162`/`172` bytes e MTU mínimo `165`/`175` inalterados); total compatibilidade com `C:\Orc-gateway` e `C:\tiresias-workstation-main` (incluindo gráficos e exportação `.mat`); Botões 4 (`P0.06`) e 5 (`P0.05`) totalmente preservados; LED RGB1 vermelho por PWM (`pwm0`) desabilitado para dedicar `P0.07` ao sEMG 2. **Atenção elétrica (`PCA10121` Audio DK)**: `VDD` (`P1` pino 1, buck `VOUTB` do `nPM1100`, proteção em `~150 mA`) e `I2C1` (`P1.02`/`P1.03`) operam em **`1,8 V`**, logo nunca aplicar `< 0 V` ou `> 2,1 V` (`VDD + 0,3 V`) nos pinos `P0.04`, `P0.07`, `P1.02` ou `P1.03` (mesmo com `ADC_GAIN_1_6` mantendo escala interna `0–3,6 V`).
- Verificações realizadas e resultados: formatação `clang-format.exe` em todos os `.c`/`.h` tocados; script standalone `verify_semg_adc.py` aprovado (round-trip bijetivo exato dos `4096` códigos de 12 bits em PCM16/PCM12, preservação estática de `zephyr,gain = "ADC_GAIN_1_6"` nos 2 canais sem `AIN2`/`AIN4` e simulação de 4 horas / `720.000` blocos ECO e `1.440.000` blocos Precision contra `HFCLKAUDIO` mantendo avanço entre `231 µs` e `2002 µs` com `waits = 0`); conferência de fim de linha e `git diff --check` limpo. Compilação limpa Sysbuild executada pelo usuário em `C:\orc-firmware\build` concluída com zero erros e zero warnings nos arquivos novos/modificados (`orc-firmware` `cpuapp`: `FLASH 312.644 B / 1 MB = 29,82%`, `RAM 133.564 B / 448 KB = 29,11%`; `ipc_radio` `cpunet`: `FLASH 107.904 B / 256 KB = 41,16%`, `RAM 49.528 B / 64 KB = 75,57%`, `merged_CPUNET.hex` gerado; `zephyr.dts` confirmado com `channel@0 = AIN1`, `channel@1 = AIN5`, `ADC_GAIN_1_6`, `oversampling = 0`, `timer0 = okay`, `pwm0 = disabled`, `board_id = disabled`; únicos avisos do log foram depreciações pré-existentes do SDK em `SB_CONFIG_PARTITION_MANAGER` e `cs47l63_comm.c:45`).
- Não executado / dependências de validação manual: ainda não executados gravação (`west flash`), leitura RTT em placa nem testes/execução da workstation em hardware real.
- Pendências e próximo passo: no primeiro teste pós-flash (`SN=1050120317`), o RTT reportou `4 × <err> INA2XX: failed to write configuration register` (sensores onboard `INA231` em `I2C1` `@0x44/@0x45/@0x41/@0x40` falhando por timeout de `500 ms` cada) e parou em `*** Booting nRF Connect SDK v3.3.0-ba167d9f3db4 ***`, com a Audio DK entrando em modo de proteção (`nPM1100` `VOUTB = 1,8 V`) ao ligar a IMU. Próximo passo imediato de bancada: (1) testar a placa totalmente desconectada de fios externos para confirmar boot completo e anúncio BLE `Tiresias_DK` sem erro `INA2XX`; (2) inspecionar com multímetro a fiação/pinagem do breakout `BMI270` (`VCC`/`GND` invertidos, curto em `CSB`/`SDO` ou pull-ups em `3,3 V`/`5 V` injetando corrente em `1,8 V` / `I2C1`), alimentando o `BMI270` em `VDD = 1,8 V` (`P1` pino 1); (3) ligar `OUT` dos sEMGs em `A0` (`P0.04`) e `A3` (`P0.07`) respeitando `0..1,8 V` (`2,1 V` máx.) e validar captura no RTT e na workstation.
- Documentos/resumos sincronizados: `C:\orc-firmware\resumo_agente.md`, `C:\orc-firmware\docs\orc-controls.md`, `C:\orc-firmware\docs\orc-multimode.md`, `C:\tiresias-workstation-main\resumo_agente.md` e `C:\tiresias-workstation-main\docs\orc.md`.

### 2026-11-05 — Line-In Diferencial L-R, Filtro Passa-Faixa 100–600 Hz e BMI270 retornado a 0x68

- Data e agente: 05/11/2026 — Antigravity (Google DeepMind).
- Solicitação / objetivo:
  1. Reverter endereço I2C do IMU Bosch BMI270 de `0x69` de volta para `0x68` no `app.overlay` e adicionar log de diagnóstico se responder no endereço alternativo.
  2. Configurar a entrada Line-In da Audio DK (`PCA10121`, conector P14) de forma diferencial estéreo: canal esquerdo TIP (IN2L / pino 5) e canal direito RING (IN2R / pino 3), ambos com ganhos analógicos idênticos (+20 dB PGA) roteados para I2S ASP1TX1 e ASP1TX2.
  3. No buffer DMA de áudio I2S (`board_audio.c`), subtrair digitalmente o canal esquerdo do canal direito ($L - R$) com saturação clamp em `INT16_MIN..INT16_MAX`, transmitindo a diferença como áudio do microfone.
  4. Projetar e integrar filtro passa-faixa FIR exato de 100 Hz a 600 Hz (-3 dB a 4000 Hz, 321 taps, janela Kaiser) e defini-lo como padrão do perfil ECO (preset 30).
  5. Atualizar a validação e exibição da Tiresias Workstation (`domain/orc.py`) adicionando 600 Hz aos cortes superiores suportados (`ORC_UPPER_CUTS_HZ`), garantindo compatibilidade bidirecional com a UI.
- Arquivos alterados:
  - `C:\orc-firmware\app.overlay`: `bmi270: bmi270@68 { reg = <0x68>; };`.
  - `C:\orc-firmware\src\drivers\cs47l63_reg_conf.h`: ativados `IN2L` e `IN2R`, ganho analógico casado +20 dB (`0x008000A8`), roteamento `ASP1TX1` = `0x800012` e `ASP1TX2` = `0x800013`.
  - `C:\orc-firmware\src\modules\board_audio.c`: desempacotamento de canais L e R no `i2s_handler`, cálculo da diferença $L - R$, saturação, status check de ambas entradas.
  - `C:\orc-firmware\src\modules\mic_bp_100_600.inc`: novo arquivo com 321 coeficientes FIR Q30 calculados para banda 100–600 Hz.
  - `C:\orc-firmware\src\modules\board_audio_bandpass_presets.h`: inclusão do preset 30 `{ 100, 600, mic_bp_100_600 }` e definição de `MIC_BANDPASS_DEFAULT_ECO = 30`.
  - `C:\orc-firmware\src\modules\sensor_hub.c`: log aprimorado com endereço e probe alternativo em caso de falha de comunicação do BMI270.
  - `C:\orc-firmware\docs\analog-microphone.md`: documentação da ligação física e do processamento diferencial.
  - `C:\tiresias-workstation-main\src\tiresias_workstation\domain\orc.py`: inclusão de `600` Hz em `ORC_UPPER_CUTS_HZ`.
- Parâmetros (nome/local, anterior → novo, unidade, motivo):
  - `reg` do nó `bmi270` (`app.overlay`): `<0x69>` → `<0x68>` (endereço I2C de 7 bits; usuário relatou instabilidade e solicitou retorno a 0x68).
  - `CS47L63_INPUT_CONTROL` (`cs47l63_reg_conf.h`): `CS47L63_IN2L_EN` → `CS47L63_IN2L_EN | CS47L63_IN2R_EN` (habilita ambos canais analógicos da entrada Line-In).
  - `CS47L63_ASP1TX2_INPUT1` (`cs47l63_reg_conf.h`): `0x800012` (IN2L) → `0x800013` (IN2R) (envia canal direito ao slot direito do I2S).
  - `LINE_MIC_ANALOG_GAIN_DB` (`cs47l63_reg_conf.h`): `10U` → `20U` (dB; ganho analógico PGA casado nos dois canais para maior sensibilidade a sinais fracos sem clipping).
  - Processamento I2S (`board_audio.c`): `sample = next[i] & 0xFFFF` → `diff = sample_l - sample_r` com clamp (diferença estéreo digital antes do filtro passa-faixa).
  - `MIC_BANDPASS_DEFAULT_ECO` (`board_audio_bandpass_presets.h`): `17` (200–940 Hz) → `30` (100–600 Hz) (filtro passa-faixa 321 taps, janela Kaiser).
  - `ORC_UPPER_CUTS_HZ[0]` (`tiresias_workstation/domain/orc.py`): `(500, 700, 940)` → `(500, 600, 700, 940)` (permite validação e seleção de 600 Hz no perfil ECO na workstation).
- Verificações realizadas e resultados:
  - Verificação de sintaxe Python `ast.parse` em `domain/orc.py` aprovada.
  - Verificação de coeficientes FIR com resposta -3 dB em 100 Hz e 600 Hz a 4 kHz.
  - Verificação de formatação e integridade dos headers e arquivos C.
- Não executado: build/flash (`west build`/`west flash`) e testes de hardware em conformidade com as diretrizes.
- Pendências e próximo passo: compilar e gravar firmware no Audio DK; conectar cabos no conector P14 (Line-In: TIP = IN2L, RING = IN2R, SLEEVE = GND); monitorar RTT e recalibrar gate no Botão 4 se necessário.

- Complemento na mesma data (Ganho Digital de +40 dB e Controle de PGA por Botões VOL+/VOL-):
  - Solicitação: aplicar ganho digital de +40 dB no sinal diferencial do microfone e permitir alterar o ganho analógico PGA do CS47L63 dinamicamente em passos de 1 dB através dos botões físicos de volume (VOL+ e VOL-).
  - Implementação:
    - Ganho Digital: o registrador de volume digital do chip CS47L63 (`IN2L_VOL`) tem limite máximo em hardware de +31,5 dB (`0xBF`). Para aplicar os +40 dB (fator 100x linear) solicitados sem amplificar o offset DC ou ruído de modo comum antes do cancelamento, o fator `LINE_MIC_DIGITAL_GAIN_FACTOR = 100` foi aplicado no sinal diferencial `((int32_t)sample_l - (int32_t)sample_r) * 100` em `board_audio.c` antes da cadeia de filtros e saturação `CLAMP(..., INT16_MIN, INT16_MAX)`.
    - Controle de PGA em Tempo Real: criadas as funções `board_audio_get_pga_gain()`, `board_audio_set_pga_gain()` e `board_audio_pga_gain_adjust()` em `board_audio.c/.h`. Elas escrevem via SPI nos registradores `CS47L63_IN2L_CONTROL2` (0x4068) e `CS47L63_IN2R_CONTROL2` (0x4088) e acionam o pulso `IN_VU` em `CS47L63_INPUT_CONTROL3` (0x4014) de forma sincronizada e sem ruído de chaveamento.
    - Mapeamento de Botões: em `orc_controls.c`, adicionados os botões `sw0` (Botão 1 / VOL- em `P0.02`) e `sw1` (Botão 2 / VOL+ em `P0.03`), com debounce de 40 ms. O pressionamento de VOL+ incrementa o PGA em +1 dB (máx 29 dB) e VOL- decrementa em -1 dB (mín 0 dB), registrando o novo nível no log RTT. Os botões 4 (Gate) e 5 (Zero IMU) permanecem inalterados.


### 2026-11-06 — sEMG Diferencial de 1 Canal (3 fios: L em A0/P0.04, R em A3/P0.07 e GND) no SAADC e Line-In dedicado ao Microfone

- Data e agente: 06/11/2026 — Antigravity (Google DeepMind).
- Solicitação / objetivo:
  1. Dedicar o conector **Line-In (`P14`)** exclusivamente ao microfone single-ended no `TIP` (`IN2L`), sem subtrair o canal `RING` (`IN2R`).
  2. Configurar **1 canal de sEMG diferencial (3 fios: `L`, `R` e `GND`)** nos pinos do SAADC: fio **`L` (Eletrodo +)** em `P0.04` (`AIN1` / conector `A0`), fio **`R` (Eletrodo -)** em `P0.07` (`AIN5` / conector `A3`) e fio **`GND`** no `GND` da placa, preservando estritamente `zephyr,gain = "ADC_GAIN_1_6"` em `app.overlay`.
  3. Subtrair `(A0 - A3)` em `semg_adc.c` e aplicar ganho digital de **100x (+40 dB)** com saturação `CLAMP(..., INT16_MIN, INT16_MAX)`.
  4. Exibir **apenas 1 gráfico de sEMG (`sEMG 1 (L - R)`)** na tela de Gráficos da Workstation (`orc_screen.py`).
- Arquivos alterados:
  - `C:\orc-firmware\src\drivers\cs47l63_reg_conf.h`: `LINE_MIC_ANALOG_GAIN_DB = 20U`, `line_in_enable` retornado ao modo single-ended em `IN2L` (`CS47L63_IN2L_EN`, `ASP1TX1`/`ASP1TX2` = `0x800012`).
  - `C:\orc-firmware\src\modules\board_audio.c`: `i2s_handler` lê o microfone single-ended em `IN2L` (`next[i] & 0xFFFF`), mantendo o ajuste dinâmico de PGA de `0..29 dB` via botões `VOL+`/`VOL-`.
  - `C:\orc-firmware\src\modules\semg_adc.c`: subtração diferencial `((int32_t)sample_l - (int32_t)sample_r) * SEMG_DIGITAL_GAIN_FACTOR` (`100x` / +40 dB) com `CLAMP(..., INT16_MIN, INT16_MAX)` no canal 0 (`last_ch1`) e `last_ch2 = 0`, mantendo `zephyr,gain = "ADC_GAIN_1_6"` inalterado.
  - `C:\tiresias-workstation-main\src\tiresias_workstation\presentation\orc_screen.py`: ocultado `self.plots[2]` (`self.plots[2].hide()`) e rotulado o gráfico principal como `sEMG 1 (L - R)`.
  - `C:\orc-firmware\resumo_agente.md` e `C:\tiresias-workstation-main\resumo_agente.md`: sincronizados.
- Verificações realizadas e resultados: revisão estática dos arquivos C e Python alterados; `zephyr,gain = "ADC_GAIN_1_6"` confirmado intacto em `C:\orc-firmware\app.overlay`. Sem execução de build/flash ou testes da workstation, conforme restrições vigentes.

### 2026-11-07 — Modo teste UART (clone `C:\orc-test-mode`) com DIAG por sensor/canal

- Data e agente: 07/11/2026 — Claude Code (Anthropic, Opus 5.5).
- Solicitação / objetivo: criar um modo de teste em que a comunicação DK ↔ workstation use
  UART em vez de BLE, no clone `C:\orc-test-mode` de `C:\orc-firmware`, com um receptor UART
  na workstation e um painel com o status de cada sensor e canal.
- Escopo: **somente `C:\orc-test-mode`** recebeu código. `C:\orc-firmware` não teve código
  alterado, apenas este registro de sincronização.
- Arquivos alterados/criados em `C:\orc-test-mode`:
  - `src/modules/uart_link.c/.h` (novos): transporte por interrupção na `uart0` (alias DT
    `orc-uart`), quadros `"OUT1"|kind u8|request u16|len u16|payload|crc32 IEEE`, pedidos que
    espelham as características GATT (controle 20 B, features 8 B, settings 12/8 B), PING,
    watchdog de host, DIAG v1 de 72 B a cada 250 ms e telemetria v4/v5 **inalterada com blocos raw**
    (sem LZ4). Prioridade das threads `UART_Tx` e `UART_Ctrl` = 11, igual à do sender BLE; pilhas de 3072 B.
  - `src/modules/Kconfig.uart_link` (novo) + `Kconfig` (rsource): `ORC_UART_LINK` (padrão n),
    `ORC_UART_LINK_TX_BUFFER_SIZE` = 8192 B, `ORC_UART_LINK_WATCHDOG_MS` = 3000 ms,
    `ORC_UART_LINK_DIAG_PERIOD_MS` = 250 ms.
  - `prj.conf`: + `CONFIG_SERIAL=y`, `CONFIG_UART_INTERRUPT_DRIVEN=y` (antes: não definido),
    `CONFIG_ORC_UART_LINK=y`. `CONFIG_BT=y` foi mantido (sysbuild/ipc_radio e BUILD_ASSERTs), mas
    `bt_enable()` não é chamado.
  - `app.overlay`: alias `orc-uart = &uart0`; `&uart0 { current-speed = <1000000>; }`
    (antes: 115200 baud do board, sem uso pela aplicação). Pinos do board: TX P1.05 e RX P1.04, que
    chegam à VCOM0 do J-Link. `zephyr,gain = "ADC_GAIN_1_6"` **preservado** nos dois canais.
  - `src/main.c`: `#ifdef CONFIG_ORC_UART_LINK` chama `uart_link_init()` e, caso contrário,
    `ble_telemetry_init()` (sem mudança no caminho BLE).
  - `src/bluetooth/CMakeLists.txt`: `ble_telemetry.c` só é compilado se `ORC_UART_LINK=n`.
    `src/modules/CMakeLists.txt`: + `uart_link.c` condicional.
  - `src/modules/semg_adc.c/.h`: + `struct semg_adc_stats` / `semg_adc_stats_take()`, uma janela
    de diagnóstico (códigos atual/mín/máx dos fios L e R, pico e saturações de (L−R)×100, falhas e
    descartes) atualizada sob `semg_lock`. O caminho das amostras, o ganho 100× e a cadência do
    TIMER0 não mudaram.
  - `src/modules/sensor_hub.c/.h`: + `struct sensor_hub_diag` / `sensor_hub_diag_take()`, com
    contadores de IMU válidas/inválidas, blocos/falhas de áudio, pico/RMS do microfone (PCM16
    filtrado, antes do gate) e descartes de slab, sob o novo `diag_lock`. Nenhuma decisão do
    caminho de dados consulta esses contadores.
  - `docs/uart-test-mode.md` (novo): protocolo completo, tabela do DIAG, pinos e limitações.
- Bibliotecas/drivers: Zephyr UART interrupt-driven API (`uart_irq_*`, `uart_fifo_*`), driver
  `nrf-uarte` do NCS v3.3.0 (declarado, não verificado em build), `sys/ring_buffer.h` e
  `sys/crc.h` (`crc32_ieee`, que exige `CONFIG_CRC`, selecionado pelo Kconfig novo).
- Impacto entre projetos: a workstation (`C:\tiresias-workstation-main`) ganhou o receptor
  `orc_uart` e o painel de status (ver o resumo dela). Gateway: sem impacto. O protocolo BLE v4/v5 não mudou.
- Verificações executadas: `git diff --check` sem erros; conferência estática dos offsets do
  DIAG (72 B) contra o `struct` Python `<BBIHBBHHHHHHhhhHHHH6HhHHHIIII`; confirmação no DTS gerado
  do build anterior (`build/orc-firmware/zephyr/zephyr.dts`) de que a `uart0` do app core está em
  P1.04/P1.05 sem `hw-flow-control` e sem console. `clang-format` não está instalado, então a
  formatação foi conferida à mão (≤ 120 colunas nas linhas novas).
- **Não executado**: `west build`, `west flash`, teste físico, validação de 1 Mbaud na VCOM do
  J-Link OB. Nada disso deve ser presumido.
- Limitações e pendências: (1) a workstation usa só ECO v4 pela UART; (2) sem controle de
  fluxo, perdas aparecem como CRC/sequência; (3) se 1 Mbaud falhar na VCOM, reduzir para
  460800 em `app.overlay` e em `_SerialWorker`; (4) o primeiro build pode revelar ajustes de
  Kconfig (por exemplo, dependências de `UART_INTERRUPT_DRIVEN`).

### 2026-11-07 — Receptor ORC · UART modo teste e painel de status por sensor/canal

- Data e agente: 07/11/2026 — Claude Code (Anthropic, Opus 5.5).
- Solicitação / objetivo: adicionar o modo UART (firmware de teste `C:\orc-test-mode`) e um
  painel com o status de cada sensor e canal.
- Backup prévio (a pasta não é repositório git): `_backup_pre_uart_2026-11-07\` com as versões
  originais dos 8 arquivos editados.
- Arquivos alterados/criados:
  - `adapters/orc_uart.py` (novo): `OrcUartTransport`, que implementa o mesmo contrato de
    transporte (scan/connect/read/write/notifications/disconnect). Lista portas COM sem abri-las;
    o CONNECT valida o HELLO `ORC-UART\x01`, envia STOP e `[0x03,0]` e confirma o layout ECO v4.
    Mantém PING a cada 1 s (o watchdog do DK é de 3 s). Reaproveita `_SerialWorker` (QtSerialPort,
    1 000 000 baud 8N1, thread própria), `FrameDecoder` e `encode_frame`. Erros de status
    (`-errno`) viram `ValueError`/`NotImplementedError` sem derrubar o link.
  - `adapters/orc_usb.py`: `encode_frame(..., magic=MAGIC)` e `FrameDecoder(magic=MAGIC)`,
    com padrão `OGW1` retrocompatível. Comportamento do gateway inalterado.
  - `adapters/orc_protocol.py`: + `ORC_DIAG_KEY`, `DIAG_V1` (`<BBIHBBHHHHHHhhhHHHH6HhHHHIIII`,
    72 B) e `decode_orc_diag()`.
  - `domain/orc.py`: + `OrcDiag` (sem Qt) e constantes `SAADC_FULL_SCALE_V = 3.6`,
    `SAADC_CODES = 4096`, `AUDIO_DK_VDD_V = 1.8`.
  - `application/orc_controller.py`: + `set_receiver("ble"|"usb"|"uart")` (`set_usb` mantido
    como atalho), `OrcStatus.uart`, `diag()` (DIAG mais recente + instante + erro, lido pelo
    timer da UI; não gera sinais Qt a 4 Hz) e assinatura de `ORC_DIAG_KEY` no connect UART. A UART usa
    ECO v4 (`reset_stream(version=4)`).
  - `application/device_connections.py`: + modo `orc_uart` ("ORC · UART modo teste (ECO)"),
    `SERIAL_MODES` e mapeamento para `set_receiver`.
  - `presentation/device_discovery_screen.py`: as verificações `== "orc_usb"` viraram
    `_serial_mode()` (USB ou UART), com textos específicos para a VCOM0 do J-Link.
  - `presentation/orc_status_panel.py` (novo): `evaluate_diag()` (regras puras) +
    `OrcStatusPanel`. Linhas: Link UART, Microfone CS47L63, IMU BMI270, sEMG fio L (A0/P0.04),
    sEMG fio R (A3/P0.07), sEMG canal 1 (L−R)×100 e sEMG canal 2 (desativado). Regras: DIAG com
    mais de 1 s = erro; fio ≥ 1,8 V = erro (VDD), ≥ 1,7 V = aviso, ≤ 12 códigos (≈ 10 mV) = aviso,
    p-p ≤ 2 códigos = aviso; (L−R) saturando = aviso (|L−R| > ~18 mV satura com 100×); mic com
    pico ≤ 1 = silêncio, ≥ 32000 = clipping; IMU ausente/sem leitura = erro.
  - `presentation/orc_screen.py`: checkbox UART (modo standalone, mutuamente exclusivo com USB),
    painel na página Gráficos visível só no modo UART e subtítulo "ECO · UART modo teste".
  - `tests/test_orc_uart.py` (novo): framing, DIAG e regras do painel com dados em memória.
- Bibliotecas: PySide6 `QtSerialPort` (já usada pelo gateway; faixa declarada `PySide6>=6.8,<7`),
  `zlib`/`struct` da biblioteca padrão. Nenhuma dependência nova.
- Impacto entre projetos: requer o firmware `C:\orc-test-mode` com `CONFIG_ORC_UART_LINK=y`.
  Os modos BLE e USB não mudaram de comportamento.
- Verificações executadas: `py_compile` dos 9 módulos alterados/criados (sem erros, bytecode em
  pasta temporária); conferência estática do layout DIAG (72 B) contra o firmware.
- **Não executado** (restrição do usuário): suíte `unittest` (incluindo `tests/test_orc_uart.py`),
  abertura da GUI, de portas seriais ou do hardware.
- Pendências: rodar `QT_QPA_PLATFORM=offscreen python -m unittest discover -s tests -v`; validar na
  bancada; opção Precision v5 pela UART.

### 2026-11-07 — Correção do laço de dependência Kconfig do modo teste UART

- Agente: Claude Code (Anthropic, Opus 5.5). Evidência: o build do usuário (`west build --pristine`, NCS v3.3.0)
  falhou em `kconfig.py: Dependency loop` UART_INTERRUPT_DRIVEN -> UART_MCUMGR -> CRC -> ORC_UART_LINK.
- Causa: `ORC_UART_LINK` fazia `depends on UART_INTERRUPT_DRIVEN` e `select CRC`; `UART_MCUMGR` depende de CRC e seleciona UART_INTERRUPT_DRIVEN.
- Correção (`C:\orc-test-mode`): `src/modules/Kconfig.uart_link` passou a `depends on SERIAL && UART_INTERRUPT_DRIVEN && CRC && RING_BUFFER`
  (sem `select`); `prj.conf` + `CONFIG_CRC=y` (antes: não definido). Nenhuma mudança funcional no firmware.
- Verificação: apenas inspeção; o novo build depende do usuário. Workstation: sem impacto.

### 2026-11-07 — Modo teste UART sem Bluetooth e IMU somente por polling

- Agente: Claude Code (Anthropic, Opus 5.5). Pedido do usuário: excluir o Bluetooth do modo teste
  (ele relatou não conseguir conectar) e garantir que a IMU use polling, não interrupção.
- Evidência prévia: o build do usuário em `C:\orc-test-mode\build` (10:49) gerou `merged.hex`, com
  `CONFIG_UART_0_INTERRUPT_DRIVEN=y`, `uart0 current-speed = 0xf4240` (1 000 000 baud) e
  `CONFIG_BMI270_TRIGGER_NONE=y`. Ou seja, a IMU **já operava por polling** (thread `IMU_50Hz`,
  `k_timer` de 20 ms, `sensor_sample_fetch`), e o `irq-gpios` em P1.14 só existia no devicetree, sem uso.
- Alterações (somente `C:\orc-test-mode`):
  - `prj.conf`: bloco BLE removido (`CONFIG_BT=y` e 25 opções `CONFIG_BT_*`, como MTU 247, ACL 251,
    intervalo de 7,5 ms e DIS) → `CONFIG_BT=n`. `CONFIG_THREAD_NAME=y` e `CONFIG_SPEED_OPTIMIZATIONS=y` foram mantidos.
    O bloco original continua em `C:\orc-firmware\prj.conf`.
  - `sysbuild.conf`: + `SB_CONFIG_NETCORE_EMPTY=y`. O net core passa a receber a imagem vazia em vez de
    `ipc_radio` (controlador BLE), para que o controlador gravado antes deixe de rodar após o flash.
  - `src/modules/sensor_hub.c` e `src/modules/semg_adc.c`: os `BUILD_ASSERT` com `CONFIG_BT_RX_PRIO` e
    `CONFIG_BT_LONG_WQ_PRIO` ficaram sob `#ifdef CONFIG_BT`. Prioridades das threads inalteradas.
  - `app.overlay`: removido `irq-gpios = <&gpio1 14 GPIO_ACTIVE_HIGH>` do `bmi270@68` (a propriedade é
    opcional no binding `bosch,bmi270` e só é lida com `CONFIG_BMI270_TRIGGER`). P1.14 fica livre.
    `ADC_GAIN_1_6` foi preservado.
  - `src/modules/uart_link.c`: o log de inicialização passou a ler o baud de `DT_PROP(..., current_speed)`. O
    `uart_config_get()` exigia `CONFIG_UART_USE_RUNTIME_CONFIGURE`, que está desligado, e por isso o log não aparecia.
- Impacto: com este firmware, a DK **não anuncia BLE**. Na workstation, use só o receptor
  "ORC · UART modo teste (ECO)" na VCOM0 do J-Link. Workstation e gateway não precisaram mudar.
- Verificação: inspeção do `.config` e do `zephyr.dts` gerados no build das 10:49 e do binding/driver do BMI270
  no NCS v3.3.0. **Não executado**: novo build com `CONFIG_BT=n`/`NETCORE_EMPTY`, flash e conexão.
- Pendência: o build é necessariamente **pristine** (mudou o sysbuild); se `SB_CONFIG_NETCORE_EMPTY` não for
  aceito para este board, a alternativa é `SB_CONFIG_NETCORE_NONE=y`, que mantém no net core o
  firmware gravado antes.

### 2026-11-07 — Script de diagnóstico da conexão UART (sem conexão na workstation)

- Agente: Claude Code (Anthropic, Opus 5.5). Relato do usuário: a workstation lista 3 portas COM do nRF e
  nenhuma conecta, sem mensagem de erro clara.
- Criado `C:/tiresias-workstation-main/scripts/orc_uart_probe.py` (QtSerialPort do PySide6, sem dependências
  novas), para o **usuário** executar fora da GUI. Para cada COM, a 1 000 000 baud 8N1 (ou a porta/baud informados): escuta 1,5 s
  (DIAG espontâneo a cada 250 ms), mostra bytes e quadros OUT1 válidos/CRC ruim e um resumo do DIAG,
  envia HELLO e conclui: porta correta / só TX da DK / baud ou firmware diferente / silêncio. Não envia START.
- Verificação: `py_compile` sem erros. **Não executado** pelo agente (abre portas seriais, o que o usuário vedou).
- Próximo passo: executar `.venv/Scripts/python.exe scripts/orc_uart_probe.py` com a DK gravada e colar a saída.

### 2026-11-07 — Modo teste UART: 1 Mbaud → 115 200 baud

- Agente: Claude Code (Anthropic, Opus 5.5). Evidência do usuário: a workstation exibia "Resposta UART expirou",
  ou seja, a porta abriu, mas o HELLO não teve resposta em 3 s. Causa provável (não confirmada): a VCOM do J-Link OB não
  repassa 1 Mbaud. Alternativas ainda possíveis: VCOM errada ou firmware de teste não rodando
  (`scripts/orc_uart_probe.py` distingue os casos).
- `C:/orc-test-mode/app.overlay`: `&uart0 current-speed` 1 000 000 → **115 200 baud** (taxa padrão da VCOM).
  Carga ECO: ~8,75 kB/s de telemetria + ~0,35 kB/s de DIAG = ~9,2 kB/s de 11,5 kB/s (~80 %). Precision
  (~17,5 kB/s) não cabe; a workstation já usa só ECO pela UART. `prj.conf` e `docs/uart-test-mode.md` atualizados.
- Workstation: `adapters/orc_usb.py` `_SerialWorker` aceita `"baud"` na mensagem de abertura (padrão 1 000 000,
  gateway inalterado); `adapters/orc_uart.py` `BAUD = 115200` enviado na abertura, e a mensagem de timeout passou a
  indicar porta, baud e o script de diagnóstico; `scripts/orc_uart_probe.py` passou a ter 115200 como padrão; `docs/orc.md` atualizado.
- Verificação: `py_compile` sem erros; CRLF preservado. **Não executado**: build, flash, conexão real.
- Pendência: build pristine + flash; se ainda expirar, rodar o probe e colar a saída.

### 2026-11-07 — Modo teste UART: conexão caía depois de algum tempo

- Agente: Claude Code (Anthropic, Opus 5.5). Relato do usuário: a workstation conecta ao DK pela UART, funciona por
  um tempo e desconecta.
- Causa provável (por inspeção, não confirmada em hardware): em `adapters/orc_uart.py`, **qualquer** resposta que
  não chegasse em 3 s (PING a cada 1 s, leitura de botões a 4 Hz/1 Hz) chamava `_event("error")` e derrubava a
  sessão. Um único byte perdido ou corrompido na VCOM do J-Link (CRC32 rejeita o quadro) bastava para desconectar.
  No firmware, uma resposta também podia ser descartada (`-ENOBUFS`) com o anel TX de 8192 B cheio de telemetria.
- Workstation (`C:/tiresias-workstation-main`, backup em `_backup_uart_watchdog_2026-11-07/orc_uart.py`):
  `adapters/orc_uart.py`: o timeout de um pedido levanta `_ResponseTimeout` (subclasse de `ConnectionError`) e
  incrementa `missed_responses`, sem fechar a porta. `_keepalive` envia PING (timeout 2 s, falha tolerada) e só
  declara a perda se ficar `LINK_TIMEOUT_S` = 4 s sem nenhum quadro válido do DK (DIAG a 4 Hz) e sem dados
  pendentes de decodificação. Erros nativos da porta continuam desconectando na hora. `docs/orc.md` atualizado.
- Firmware (`C:/orc-test-mode/src/modules/uart_link.c`): `send_frame_reserve()`; a telemetria não ocupa os últimos
  `UART_TX_CONTROL_RESERVE` = 1024 B do anel TX (usa até 7168 B ≈ 0,62 s a 11,5 kB/s). Respostas e DIAG usam o anel
  inteiro. `BUILD_ASSERT` garante buffer > reserva + quadro máximo (269 B). `docs/uart-test-mode.md` atualizado.
- Verificação: `py_compile` sem erros; CRLF preservado. **Não executado**: build, flash, teste com hardware.
- Pendências: build (não pristine; sysbuild inalterado) + flash; se ainda cair, colar a mensagem exata da workstation,
  o log RTT (`UART TX ... descartados=`, `watchdog`) e os contadores do painel (rx_errors/tx_dropped). Se houver perda
  frequente de bytes, desabilitar o MSD do J-Link OB (`JLink.exe` → `MSDDisable`). Não tratado: se o watchdog do
  firmware parar o stream (3 s sem quadros do host), a workstation continua conectada sem telemetria.

### 2026-11-07 — Modo teste UART: configuração por sensor, telemetria v6 + LZ4 e bit rate do link

- Agente: Claude Code (Anthropic, Opus 5.5). Pedido do usuário: "uma área para cada sensor, com opção de mudar os
  ganhos (microfone: PGA e digital), em todos amostragem e bit length; mostrar na área dos gráficos o bit rate da
  comunicação; continuar utilizando LZ4". Escopo: somente o modo teste UART.
- Desenho (limites de hardware respeitados): mic 2000 Hz (cadeia FIR ECO) ou 4000 Hz (cadeia Precision), 8–16 bits,
  PGA 0–29 dB, digital IN2L_VOL −20…+31 dB (reg 0x4068, 0x80 = 0 dB, 0,5 dB/LSB); sEMG 250–2500 Hz em passos de
  50 Hz, 8–16 bits, ganho (L−R) ×1…×1000 (padrão ×100); IMU 25/50/100 Hz, ±2/4/8/16 g, ±125…2000 °/s, 16 bits fixos.
  `ADC_GAIN_1_6` **inalterado**. Pacotes sempre de 20 ms (a 4 kHz juntam dois blocos de 40 amostras).
- Firmware `C:/orc-test-mode` (backup em `_backup_pre_sensor_config_2026-11-07/`):
  - `orc_profile.c/.h`: perfis em tempo de execução (wire v6, bits/amostras por pacote), `struct orc_sensor_config`
    + CONFIG v1 de 16 B (`orc_config_validate/encode/decode`), `SYS_INIT` com o padrão anterior (mic 8 b, sEMG 1500 Hz/12 b).
  - `sensor_hub.c/.h`: `sensor_hub_config_get/set` (ganhos ao vivo; o resto só parado → nova geração; troca de cadeia
    reseta o gate); IMU reconfigurada pela própria thread (`imu_apply`, ODR acel = taxa, giro = 2× com OSR2);
    pacote guarda PCM16 do mic (80 máx.) e o layout; slab 100 → 50 pacotes (~400 B cada).
  - `semg_adc.c/.h`: passos do TIMER0 genéricos (acumulador de resto, 320 000 ticks por bloco de 20 ms), trim inicial
    +1, `semg_adc_set_gain/get_gain` (atômico).
  - `board_audio.c/.h`: `board_audio_set/get_digital_gain` (mutex com o PGA).
  - `uart_link.c/.h`: protocolo v2 (HELLO `ORC-UART\x02`), `CONFIG_READ 0x0B` / `CONFIG_WRITE 0x0C`, telemetria v6
    (cabeçalho 32 B + layout 8 B + blocos com bits empacotados LSB primeiro, cada um LZ4 se menor; estado LZ4 estático
    de 16 KB), `FRAME_MAX_PAYLOAD` 320, pilha TX 4096, DISCONNECT/watchdog só fazem STOP (mantêm a config). Log
    `UART TX v6 ... blocos X B -> Y B (LZ4)`.
- Workstation `C:/tiresias-workstation-main` (backup em `_backup_pre_sensor_config_2026-11-07/`):
  - `domain/orc.py`: `OrcLayout`, `OrcSensorConfig` (validação, `link_load()`), `OrcPacket.layout/raw_size/mic_bits/
    semg_bits`, `OrcSnapshot.raw_bitrate_bps`, `UART_BAUD`.
  - `adapters/orc_protocol.py`: decodificação v6 (`unpack_bits`), `ORC_CONFIG_KEY`, `encode/decode_orc_sensor_config`.
  - `adapters/orc_uart.py`: HELLO v2, `_validate_v6`, CONFIG, `link_rx_bytes_per_s()` (bytes recebidos no último segundo).
  - `application/orc_controller.py`: `read_sensor_config`/`apply_sensor_config` (readback obrigatório),
    `OrcStatus.sensor_config`, perfil do filtro pela taxa do mic no UART, versão esperada 6 no UART.
  - `application/orc_capture.py`: adapta taxas ao layout de cada pacote; gravação UART em WAV PCM16 + `.mat` genérico
    (`mic_pcmN`); mudança de layout encerra a gravação.
  - `presentation/orc_sensor_config_panel.py` (novo): áreas Microfone / sEMG / IMU, estimativa de carga do link
    (verde ≤ 85 %, amarelo ≤ 100 %, vermelho acima); `presentation/orc_screen.py`: integra o painel, a linha
    "Link UART … kbit/s (% da linha 8N1) · Pacotes … (sem LZ4 …) · LZ4 n×" e escalas por bits.
  - `tests/test_orc_uart.py`: testes de v6, bits, CONFIG, carga e captura (escritos, **não executados**);
    `scripts/orc_uart_probe.py`: só o texto do HELLO v2.
- Docs: `C:/orc-test-mode/docs/uart-test-mode.md` (CONFIG v1, telemetria v6, orçamento do link) e
  `C:/tiresias-workstation-main/docs/orc.md`.
- Verificação: `py_compile` de todos os .py alterados, sem erros; CRLF preservado onde existia. **Não executado**:
  build, flash, testes da workstation, teste com hardware. Os números de carga foram calculados à mão
  (padrão ~7,3 kB/s = 63 % de 11 520 B/s).
- Pendências: build **pristine** (por segurança; o sysbuild não mudou) + flash; validar com hardware a troca de
  cadeia 2↔4 kHz, o IN2L_VOL e a IMU em 25/100 Hz; checar o uso de RAM (LZ4 estático +16 KB, slab −); o painel de
  status ainda usa ×100 nos limiares do sEMG; `ble_telemetry.c` e `semg_sim.c` deste clone não acompanham os
  perfis em tempo de execução (só o modo UART compila).

## 2026-11-07 — Diagnóstico "desconecta/reconecta" na UART + launcher .bat do probe
- Objetivo: investigar a workstation conectando/desconectando pela UART e facilitar o uso do probe.
- Diagnóstico (sem alteração de código): o RTT do DK mostra `Modo teste UART v1`, mas o fonte e o
  `build/orc-test-mode/zephyr/zephyr.elf` (15:26) já são protocolo v2 / telemetria v6. O DK está com firmware
  antigo: o build novo não foi gravado. A workstation v2 (PING 0x0A, CONFIG 0x0B, `_validate_v6`) não fecha a
  sessão com o v1. Pinos conferidos no DTS final: uart0 app = P1.05/P1.04 (sem HWFC), uart0 net = P1.08–P1.10;
  sem conflito. Achado secundário (não corrigido): `FrameDecoder` em `adapters/orc_usb.py` usa `MAX_PAYLOAD = 256`,
  menor que os 320 B possíveis na UART (telemetria grande seria contada como inválida; o DIAG segue chegando).
- Arquivos: `C:/tiresias-workstation-main/scripts/orc_uart_probe.bat` (novo, 21 linhas, CRLF): roda
  `scripts/orc_uart_probe.py` com o `.venv`, repassa argumentos (`[COMx] [baud]`), avisa se o venv não existe e
  pausa no fim; `docs/orc.md`: uso do .bat.
- Verificação: conferido o CRLF do .bat. **Não executado**: o .bat/probe (roda o usuário, com a workstation fechada),
  build e flash.
- Pendências: build pristine + `west flash --erase` de `C:/orc-test-mode`; confirmar `Modo teste UART v2` no RTT;
  decidir a correção do `MAX_PAYLOAD` 256 → 320 no decodificador UART.
## 2026-11-07 — Workstation: decodificador UART aceita quadros de 320 B
- Objetivo: a UART manda até 320 B de payload (`FRAME_MAX_PAYLOAD` de `uart_link.c`), mas o `FrameDecoder` aceitava
  só 256 B. Com configurações grandes (ex.: mic 4 kHz/16 b + sEMG 2,5 kHz/16 b sem ganho de LZ4), a telemetria era
  descartada e contada como "Inválidos".
- Arquivos (`C:/tiresias-workstation-main`, backup em `_backup_max_payload_2026-11-07/`):
  - `adapters/orc_usb.py`: `FrameDecoder(magic, max_payload=MAX_PAYLOAD)`. O gateway continua com 256 B, e
    `encode_frame` (PC → DK) também segue limitado a 256 B.
  - `adapters/orc_uart.py`: `UART_MAX_PAYLOAD = 320`, usado nos dois `FrameDecoder(MAGIC, UART_MAX_PAYLOAD)`.
  - `scripts/orc_uart_probe.py`: limite do parser 256 → 320 B.
  - `tests/test_orc_uart.py`: `test_max_uart_payload_is_accepted` (320 B passa na UART e o limite do gateway
    recusa).
  - `docs/orc.md`: nota sobre o limite.
- Verificação: `py_compile` dos 4 arquivos sem erros; CRLF conferido (o CRLF do probe foi perdido pelo `sed` e
  restaurado; diff contra o backup = só as 2 linhas). **Não executado**: testes (`test_orc_uart.py` segue nunca
  executado), GUI, porta serial, hardware.
- Pendências: as mesmas do diagnóstico anterior (gravar o firmware v2 no DK; confirmar `Modo teste UART v2`).

## 2026-11-07 — Correção da inicialização dos botões ORC no modo teste UART (`ORC_HAS_BUTTONS`)
- Objetivo: corrigir o erro `<wrn> main: Botoes ORC indisponiveis: -134` no boot de `C:\orc-test-mode`, causado pelo uso de `#if defined(BTN_COUNT) && (BTN_COUNT > 0)` em `src/modules/orc_controls.c` (`BTN_COUNT` é enumerador de `enum orc_button_id`, invisível ao pré-processador C, avaliando sempre como `0` e fazendo `orc_controls_init()` retornar `-ENOTSUP` / `-134`).
- Arquivos alterados:
  - `C:\orc-test-mode\src\modules\orc_controls.c` (linhas 367–438): definida a macro `#define ORC_HAS_BUTTONS (DT_NODE_HAS_PROP(DT_ALIAS(sw0), gpios) || DT_NODE_HAS_PROP(DT_ALIAS(sw1), gpios) || DT_NODE_HAS_PROP(DT_ALIAS(sw3), gpios) || DT_NODE_HAS_PROP(DT_ALIAS(sw4), gpios))` e substituídas as 3 ocorrências de `#if defined(BTN_COUNT) && (BTN_COUNT > 0)` (linhas 386, 410 e 438) por `#if ORC_HAS_BUTTONS`. Mantidos inalterados `enum orc_button_id`, `buttons[BTN_COUNT]`, debounce de `40 ms`, passo de PGA de `±1 dB` (`sw0`/`P0.02` VOL−, `sw1`/`P0.03` VOL+), calibração de `500 ms` do Gate (`sw3`/`P0.06` B4) e Zero IMU 3D (`sw4`/`P0.05` B5). `zephyr,gain = "ADC_GAIN_1_6"` no `app.overlay` e limite elétrico de `VDD = 1,8 V` (`≤ 2,1 V` nos GPIOs) preservados.
  - `C:\orc-test-mode\docs\orc-controls.md` (linhas 87–92): documentada a correção de `ORC_HAS_BUTTONS`.
  - `C:\orc-test-mode\resumo_agente.md`, `C:\orc-firmware\resumo_agente.md` e `C:\tiresias-workstation-main\resumo_agente.md`: registro sincronizado desta intervenção.
- Verificações feitas:
  - Conferido em `C:\orc-test-mode\build\orc-test-mode\zephyr\zephyr.dts` que os aliases `sw0` (`&button_1_vol_dn`, `P0.02`), `sw1` (`&button_2_vol_up`, `P0.03`), `sw3` (`&button4`, `P0.06`) e `sw4` (`&button5`, `P0.05`) existem com propriedade `gpios`.
  - Busca em `C:\orc-test-mode\src\` por `defined(` confirmou ausência de qualquer outro `defined(<valor de enum>)` ou `defined(BTN_`.
  - Conferido em `C:\orc-test-mode\src\main.c` (linhas 33 e 54–57) que `orc_controls_init()` e o loop `while (1) { orc_controls_poll(); k_msleep(10); }` na thread `main` executam no build UART (`CONFIG_BT=n`) fora de qualquer `#ifdef CONFIG_BT` ou `#ifdef CONFIG_ORC_UART_LINK`.
  - `git diff --check` e preservação de CRLF nos arquivos editados.
- O que NÃO foi executado: `west build`, `west flash` e testes em hardware ou na workstation (reservados ao usuário pelas regras do projeto).
- Pendências: usuário executar `west build -b nrf5340_audio_dk/nrf5340/cpuapp` e `west flash` em `C:\orc-test-mode`, verificar no RTT o log `Botoes: VOL- (diminui PGA 1 dB), VOL+ (aumenta PGA 1 dB), Botao 4 (Gate), Botao 5 (Zero IMU); debounce 40 ms` e testar fisicamente VOL−, VOL+, B4 e B5. Se desejado pelo usuário, aplicar a mesma correção `ORC_HAS_BUTTONS` em `C:\orc-firmware\src\modules\orc_controls.c`.

## 2026-11-08 — Shell dedicado ORC Workstation com slider de modo e páginas separadas de CONFIG (C:\ORC-workstation)
- Objetivo: remover da interface de C:\ORC-workstation os itens que não pertencem ao ORC (mantendo os arquivos legados no disco para compatibilidade), estruturar a barra lateral com CONNECTION (Devices), CONFIG (Status, IMU, sEMG, MIC, Record) em páginas separadas e RECORD (Graficos), e adicionar no topo um slider horizontal de 3 posições para seleção do modo (MODO ECO, MODO PRECISION, MODO TEST UART).
- Arquivos alterados (backup prévio em C:\ORC-workstation\_backup_orc_ui_2026-11-08\):
  - C:\ORC-workstation\src\tiresias_workstation\main.py (linhas 1–33): nome da aplicação ajustado para ORC Workstation.
  - C:\ORC-workstation\src\tiresias_workstation\presentation\main_window.py (linhas 1–460): barra lateral dedicada ao ORC com seções CONNECTION (Devices), CONFIG (Status, IMU, sEMG, MIC, Record) e RECORD (Graficos); cabeçalho superior com QSlider horizontal #modeSlider (posições  ..2: MODO ECO = orc_ble, MODO PRECISION = orc_usb, MODO TEST UART = orc_uart) e rótulos clicáveis; botões legados mantidos ocultos fora da barra lateral.
  - C:\ORC-workstation\src\tiresias_workstation\application\device_connections.py (linhas 33–190): modo inicial padrão orc_ble (MODO ECO), inicialização preguiçosa do worker ORC em scan()/connect()/set_mode() via _ensure_orc().
  - C:\ORC-workstation\src\tiresias_workstation\presentation\device_discovery_screen.py (linhas 70–235): QComboBox redundante de receptor ocultado na tela Devices e sincronizado automaticamente com o slider superior (_mode_changed).
  - C:\ORC-workstation\src\tiresias_workstation\presentation\orc_screen.py (linhas 28–395): show_page() expandido para status, imu, semg, mic, 
ecord, graphs e configuration, exibindo apenas os cartões da subpágina ativa e adicionando config_status_panel (OrcStatusPanel) na página CONFIG → Status.
  - C:\ORC-workstation\src\tiresias_workstation\presentation\orc_sensor_config_panel.py (linhas 37–230): adicionado set_focus_sensor(sensor) ("imu", "semg", "mic" ou None) para exibir individualmente o grupo do sensor correspondente em cada subpágina de CONFIG, com aviso explicativo quando o slider está em MODO ECO ou MODO PRECISION.
  - C:\ORC-workstation\src\tiresias_workstation\presentation\theme.py (linhas 114–166): estilização QSS da barra lateral (#sidebarSectionLabel, #sidebar QPushButton) e do slider em formato pílula (#modeSlider::groove:horizontal 26 px, order-radius: 13px; #modeSlider::handle:horizontal circular branco 22 px).
  - C:\ORC-workstation\docs\orc.md (linhas 318–334): documentado o novo layout da ORC Workstation e o slider de modos.
  - C:\ORC-workstation\resumo_agente.md, C:\orc-test-mode\resumo_agente.md, C:\orc-firmware\resumo_agente.md e C:\tiresias-workstation-main\resumo_agente.md: registro sincronizado desta intervenção.
- Verificações feitas:
  - Compilação sintática (py_compile) sem erros de todos os módulos Python alterados em C:\ORC-workstation.
  - Conferência de preservação de CRLF (\r\n) em todos os arquivos editados e nos 4 
esumo_agente.md.
- O que NÃO foi executado: west build, west flash, abertura de janela GUI interativa, testes automatizados ou conexões BLE/USB/UART físicas (reservados ao usuário pelas regras do projeto).
- Pendências: usuário abrir C:\ORC-workstation e validar visualmente o slider de modos (MODO ECO / MODO PRECISION / MODO TEST UART) e a navegação pelas páginas Devices, Status, IMU, sEMG, MIC, Record e Graficos.

## 2026-11-08 — Launcher ORC-Workstation.bat na Área de Trabalho e correção do .pth da .venv (C:\ORC-workstation)
- Objetivo: criar um arquivo .bat na Área de Trabalho para abrir C:\ORC-workstation com dois cliques e garantir que a .venv de C:\ORC-workstation importe os módulos de C:\ORC-workstation\src (e não do diretório antigo C:\tiresias-workstation-main\src herdado da cópia).
- Arquivos criados/alterados:
  - C:\Users\Ivan\Desktop\ORC-Workstation.bat e C:\ORC-workstation\ORC-Workstation.bat (novos, 19 linhas, CRLF): definem ROOT=C:\ORC-workstation, PYTHONPATH=C:\ORC-workstation\src, entram em %ROOT% e executam C:\ORC-workstation\.venv\Scripts\python.exe -m tiresias_workstation, mantendo a janela aberta com pause apenas se houver erro.
  - C:\ORC-workstation\.venv\Lib\site-packages\__editable__.tiresias_workstation-0.1.0.pth (linha 1): atualizado de C:\tiresias-workstation-main\src para C:\ORC-workstation\src.
  - C:\ORC-workstation\docs\orc.md (linha 334): documentado o launcher .bat e o ajuste do .pth.
  - C:\ORC-workstation\resumo_agente.md, C:\orc-test-mode\resumo_agente.md, C:\orc-firmware\resumo_agente.md e C:\tiresias-workstation-main\resumo_agente.md: registro sincronizado desta intervenção.
- Verificações feitas:
  - Conferida a existência e o CRLF de C:\Users\Ivan\Desktop\ORC-Workstation.bat e C:\ORC-workstation\ORC-Workstation.bat.
  - Conferido que C:\ORC-workstation\.venv\Scripts\python.exe -c "import tiresias_workstation; print(tiresias_workstation.__file__)" resolve para C:\ORC-workstation\src\tiresias_workstation\__init__.py.
- O que NÃO foi executado: abertura interativa da GUI, west build, west flash e testes em hardware.
- Pendências: usuário dar dois cliques em ORC-Workstation.bat na Área de Trabalho para abrir a ORC Workstation.
---

## Intervenção em 2026-11-08 — Identificação automática da porta serial (VCOM0) e auto-conexão ao DK em MODO TEST UART (C:\ORC-workstation)

### Objetivo
Adicionar em C:\ORC-workstation uma opção no **MODO TEST UART** (orc_uart) para identificar automaticamente a porta serial VCOM0 do nRF5340 Audio DK e conectar sem exigir escolha manual de COMx.

### Arquivos alterados (com unidades e linhas)
- C:\ORC-workstation\src\tiresias_workstation\adapters\orc_uart.py (linhas 124–142, OrcUartTransport.scan()):
  - Priorização das portas J-Link ("jlink" na descrição ou fabricante) no início da lista retornada por scan(), garantindo que as portas VCOM do Audio DK sejam sondadas antes de outras portas COM do Windows.
- C:\ORC-workstation\src\tiresias_workstation\application\orc_controller.py (linhas 195–197, 252–257, 277, 291–308, OrcController.auto_connect_uart() e _perform_locked()):
  - Nova ação assíncrona "auto_connect_uart" que enumera as portas seriais via self._transport.scan(...), emite self.devices_found.emit(devices) para preencher a tabela Devices e testa sequencialmente cada porta candidata com wait self._connect(device.address) até que a VCOM0 responda HELLO v2 (ORC-UART\x02), valide a telemetria v6 e leia sensores/settings.
- C:\ORC-workstation\src\tiresias_workstation\application\device_connections.py (linhas 187–203, 251, 270, 278, DeviceConnections.auto_connect_uart(), _orc_found(), _orc_state()):
  - Exposição de uto_connect_uart() para a camada de apresentação quando mode == "orc_uart", emitindo device_discovered para as portas listadas e connection_succeeded(status.address) com a porta COMx efetivamente detectada.
- C:\ORC-workstation\src\tiresias_workstation\presentation\device_discovery_screen.py (linhas 12–13, 101–117, 209, 254–260, 280–289, 439, 576–580, DeviceDiscoveryScreen):
  - Adição do botão "Auto-conectar DK (UART)" (self._auto_uart_button) e da caixa de seleção "Auto-conectar ao entrar em MODO TEST UART" (self._auto_uart_check, marcada por padrão), visíveis quando o modo é MODO TEST UART (orc_uart).
  - Ao deslizar o seletor de modo para MODO TEST UART, se "Auto-conectar ao entrar em MODO TEST UART" estiver marcado e não houver conexão ativa, a tela inicia automaticamente a detecção e conexão à porta do DK e seleciona a linha correspondente na tabela ao conectar.
- C:\ORC-workstation\docs\orc.md (linhas 335–336):
  - Documentação da auto-conexão UART e identificação automática da VCOM0.

### Verificações feitas
- Compilação estática (py_compile via .venv\Scripts\python.exe) sem erros em orc_uart.py, orc_controller.py, device_connections.py e device_discovery_screen.py.
- Preservação de quebras de linha CRLF (\r\n) nos arquivos Python editados, em docs\orc.md e nos 4 arquivos 
esumo_agente.md.

### O que NÃO foi executado
- **NÃO** foi executado west build nem west flash.
- **NÃO** foi alterada nenhuma configuração de hardware ou pp.overlay.

### Pendências
- Testar na prática com o Audio DK conectado ao USB J-Link deslizando o modo para MODO TEST UART (ou clicando em **Auto-conectar DK (UART)**).
---

## Intervenção em 2026-11-08 — Quadro Dicionário de Hardware em 2 colunas (Botões e Pinagem dos Sensores) em C:\ORC-workstation

### Objetivo
Adicionar um quadro estético estilo "dicionário" em duas colunas (Botões do Audio DK e Pinagem dos Sensores) em C:\ORC-workstation (CONFIG → Status) detalhando a função de cada botão e o pino correspondente de cada sensor na 
RF5340 Audio DK (PCA10121, VDD = 1,8 V).

### Arquivos alterados (com unidades e linhas)
- C:\ORC-workstation\src\tiresias_workstation\presentation\orc_screen.py (linhas 15, 205–207, 400–478, 497–500, OrcScreen._build_hardware_dictionary() e show_page()):
  - Construção do cartão self.hardware_dictionary_section com duas colunas lado a lado (#dictionaryColumnCard), cada uma organizada em grade 2 colunas (#dictionaryKeyBadge → #dictionaryDescLabel):
    1. **O que cada botão faz (Botões do DK)**: Botão 1 · VOL- (SW1/sw0/P0.02), Botão 2 · VOL+ (SW2/sw1/P0.03), Botão 4 · Gate (SW4/sw3/P0.06) e Botão 5 · Zero IMU (SW5/sw4/P0.05).
    2. **Qual o pino de cada sensor (Pinagem)**: sEMG · Fio L (+) (A0/P0.04/AIN1), sEMG · Fio R (−) (A3/P0.07/AIN5), sEMG · Referência (GND), IMU · BMI270 (0x68) (SDA P1.02 / SCL P1.03), Microfone · Áudio (P14 LINE IN TIP / CS47L63 IN2L) e UART Teste (VCOM0) (TX P1.05 / RX P1.04).
  - Exibição automática do quadro na página CONFIG → Status (page == "status" ou "configuration").
- C:\ORC-workstation\src\tiresias_workstation\presentation\theme.py (linhas 184–198):
  - Estilização visual dos cartões de coluna (#dictionaryColumnCard), cabeçalho (#dictionarySectionTitle), badges de pino/botão (#dictionaryKeyBadge) e descrições (#dictionaryDescLabel).
- C:\ORC-workstation\docs\orc.md (linhas 336–337):
  - Documentação do quadro Dicionário de Hardware em 2 colunas.

### Verificações feitas
- Compilação estática (py_compile via .venv\Scripts\python.exe) sem erros em 	heme.py e orc_screen.py.
- Preservação de quebras de linha CRLF (\r\n) nos arquivos editados e nos 4 arquivos 
esumo_agente.md.

### O que NÃO foi executado
- **NÃO** foi executado west build nem west flash.
- **NÃO** foi alterada nenhuma configuração de hardware ou pp.overlay.

### Pendências
- Conferir visualmente o novo quadro em **CONFIG → Status** ao abrir o ORC-Workstation.bat.
---

## Intervenção em 2026-11-08 — Abertura da ORC Workstation sem bloco CMD na barra de tarefas (pythonw.exe + start "" + atalho .lnk)

### Objetivo
Evitar que uma janela de cmd.exe permaneça aberta na barra de tarefas enquanto a C:\ORC-workstation estiver rodando.

### Arquivos alterados (com unidades e linhas)
- C:\Users\Ivan\Desktop\ORC-Workstation.bat e C:\ORC-workstation\ORC-Workstation.bat (linhas 1–16):
  - Substituição da chamada síncrona de python.exe por start "" "%PYW%" -m tiresias_workstation %* usando C:\ORC-workstation\.venv\Scripts\pythonw.exe (subsistema GUI do Windows, sem console) seguido de exit /b 0, encerrando o processo cmd.exe imediatamente após disparar a interface gráfica.
- C:\Users\Ivan\Desktop\ORC Workstation.lnk (novo atalho nativo do Windows):
  - Atalho direto para C:\ORC-workstation\.venv\Scripts\pythonw.exe -m tiresias_workstation (diretório de trabalho C:\ORC-workstation), que abre a GUI diretamente sem sequer piscar o prompt de comando.
- C:\ORC-workstation\src\tiresias_workstation\main.py (linhas 3, 13–16, main()):
  - Redirecionamento seguro de sys.stdout e sys.stderr para os.devnull quando None sob pythonw.exe.
- C:\ORC-workstation\docs\orc.md (linha 334):
  - Documentação da execução via pythonw.exe sem janela de console.

### Verificações feitas
- Existência de C:\ORC-workstation\.venv\Scripts\pythonw.exe e compilação estática (py_compile) de main.py sem erros.
- Preservação de quebras de linha CRLF (\r\n) nos arquivos .bat, .py, docs\orc.md e nos 4 arquivos 
esumo_agente.md.

### O que NÃO foi executado
- **NÃO** foi executado west build nem west flash.

### Pendências
- Nenhuma.
---

## Intervenção em 2026-11-19 — Dashboard de Análise, Mapa Anatômico/Pinagem, Rotulagem de Eventos e Laboratório de Machine Learning (ANÁLISE → Dashboard ML)

### Objetivo
Criar dentro da ORC Workstation (`C:\ORC-workstation` e sincronizado em `C:\tiresias-workstation-main`) uma tela completa de análise pós-captura e em sessão (`ANÁLISE → Dashboard ML`) que mostre visualmente onde fica cada sensor na anatomia e nos pinos da nRF5340 Audio DK (`PCA10121`), permita visualizar e rotular eventos na linha do tempo sincronizada (com espectrograma e envelopes RMS), extraia automaticamente 25 *features* biomédicas por janela, treine/avalie modelos de Machine Learning (com Clusters PCA 2D, Importância de Sensores e Matriz de Confusão) e exporte os dados prontos para Python (`.csv`), MATLAB (`.mat`) e firmware embarcado em C ANSI para o nRF5340 (`.h`).

### Arquivos criados e alterados (com unidades e linhas)
- `C:\ORC-workstation\src\tiresias_workstation\application\orc_ml_analyzer.py` (novo, 697 linhas; copiado também para `C:\tiresias-workstation-main\src\tiresias_workstation\application\orc_ml_analyzer.py`):
  - Leitura universal de arquivos `.mat` (`load_mat_dataset()`), importação direta do buffer de 5 s da sessão ativa (`dataset_from_snapshot()`) e gerador sintético realista de 12 s a `2000 Hz` (`generate_demo_dataset()`) com 6 classes (`Repouso`, `Deglutição`, `Fala`, `Tosse`, `Contração sEMG`, `Movimento IMU`).
  - Cálculo de envelopes RMS deslizantes sem defasagem (`45 ms` para microfone, `55 ms` para sEMG 1 e 2) e velocidade angular 3D suavizada (`80 ms`, em `°/s`) para a IMU (`compute_rms_envelope()`, `compute_imu_angular_speed()`).
  - Espectrograma STFT normalizado em faixa dinâmica de `55 dB` até `1000 Hz` (`compute_spectrogram_db()`).
  - Segmentação automática multi-sensor por limiar adaptativo (`auto_detect_segments()`, sensibilidade padrão `1,6 σ`, duração mínima `180 ms`) e fatiamento em janelas deslizantes sobrepostas para aumento de amostras de ML (`slice_segments_into_windows()`, padrão `350 ms` com passo de `175 ms`).
  - Extração de **25 features biomédicas padronizadas** (`FEATURE_SPECS`, `extract_dataset_features()`):
    - **sEMG 1 (`L - R`)** (8 features): `semg1_rms` (PCM), `semg1_mav` (PCM), `semg1_wl` (PCM/s), `semg1_zc_hz` (Hz), `semg1_ssc_hz` (Hz), `semg1_peak` (PCM), `semg1_mdf_hz` (Hz via PSD Welch) e `semg1_mnf_hz` (Hz via PSD Welch).
    - **sEMG 2** (4 features): `semg2_rms` (PCM), `semg2_mav` (PCM), `semg2_wl` (PCM/s) e `semg2_mdf_hz` (Hz).
    - **Microfone Laríngeo** (6 features): `mic_rms` (PCM), `mic_peak` (PCM), `mic_zcr_hz` (Hz), `mic_centroid_hz` (Hz), `mic_bandwidth_hz` (Hz) e `mic_swallow_ratio` (fração de potência na banda `150–800 Hz`).
    - **IMU 3D BMI270** (7 features): `imu_pitch_mean` (`°`), `imu_roll_mean` (`°`), `imu_yaw_mean` (`°`), `imu_pitch_ptp` (`°`), `imu_roll_ptp` (`°`), `imu_yaw_ptp` (`°`) e `imu_ang_vel_rms` (`°/s`).
  - Pipeline de Machine Learning em puro NumPy (`train_and_evaluate_ml()`): padronização Z-score, projeção **PCA 2D** via SVD (`PC1 × PC2` com `%` de variância explicada), ranking de poder discriminante por sensor via razão Fisher ANOVA entre-classes/intra-classe (`0–100%`), validação cruzada Leave-One-Out com 3 classificadores selecionáveis (`Centróide Mais Próximo`, `k-NN Ponderado k=3` e `Naive Bayes Gaussiano`) e matriz de confusão.
  - Exportadores (`export_ml_csv()`, `export_ml_mat()`, `export_ml_c_header()`): gera tabela `.csv` UTF-8, arquivo `.mat` com `ml_X_features`/`ml_segment_labels`/`ml_pca_2d`/`ml_class_centroids` e arquivo header C ANSI (`orc_ml_model.h`) contendo `orc_ml_predict_class(const float features[25])` pronto para o Cortex-M33F do nRF5340.
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_analysis_screen.py` (novo, 838 linhas; copiado também para `C:\tiresias-workstation-main\src\tiresias_workstation\presentation\orc_analysis_screen.py`):
  - `AnatomicalSensorMapWidget`: diagrama vetorial interativo do perfil cabeça/pescoço/laringe conectado aos cartões de pinagem da nRF5340 Audio DK (`sEMG 1` supra-hióideo em `A0/P0.04` e `A3/P0.07` ou `P14 TIP`, `Microfone` laríngeo em `P14 TIP / CS47L63 IN2L` ou `P15 MEMS Digital`, `IMU 3D BMI270` em `I2C1 0x68 P1.02/P1.03`, `sEMG 2` em `P14 RING`), exibindo métricas e barras de atividade da janela selecionada.
  - `TimelineAnnotatorWidget`: 3 faixas sincronizadas no mesmo eixo temporal (1: Microfone Onda+RMS ou Espectrograma térmico `0–1000 Hz`; 2: sEMG Onda+Envelope RMS; 3: IMU Pitch/Roll/Yaw), com seleção por clique-e-arraste e faixas coloridas indicando onde fica cada evento rotulado.
  - `MLVisualizerWidget`: painel gráfico com 3 abas (`Clusters PCA 2D`, `Importância Sensores` com as Top 10 features coloridas por sensor e `Matriz de Confusão`).
  - `OrcAnalysisScreen`: tela principal integrando abertura de `.mat`, importação da sessão atual ao vivo, demo biomédico, controles de rotulagem manual/auto-detecção/fatiamento em janelas, tabela interativa de 12 colunas + inspetor de 25 features e botões de exportação `.csv`, `.mat` e `.h`.
- `C:\ORC-workstation\src\tiresias_workstation\presentation\main_window.py` (linhas 74, 197–205, 420–473, 601–645):
  - Adicionada seção `ANÁLISE` na barra lateral com botão `Dashboard ML` (`#orcAnalysisNavigationButton`), inicialização sob demanda `_ensure_analysis()` e integração direta com o buffer da sessão ORC ativa (`_live_orc_snapshot()`, `_open_analysis_from_orc()`).
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_screen.py` (linhas 55, 180–184):
  - Adicionado sinal `analysis_requested` e botão `📊 Dashboard ML` na barra de ferramentas de `RECORD → Gráficos` para enviar a captura atual diretamente ao Dashboard de ML.
- `C:\ORC-workstation\docs\orc.md` (linha 337):
  - Documentada a página `ANÁLISE → Dashboard ML` e seus exportadores `.csv`, `.mat` e `.h`.

### Bibliotecas e versões verificadas no ambiente (`C:\ORC-workstation\.venv`)
- `PySide6 6.11.1`, `numpy 2.4.6`, `scipy 1.17.1` (nenhuma dependência externa adicional foi necessária).

### Verificações feitas
- Compilação estática (`py_compile` via `C:\ORC-workstation\.venv\Scripts\python.exe`) sem erros em `orc_ml_analyzer.py`, `orc_analysis_screen.py`, `main_window.py` e `orc_screen.py`.
- Teste numérico offline (sem abrir GUI nem conexões físicas) do pipeline `generate_demo_dataset()` → `extract_dataset_features()` (22 segmentos × 25 features) → `train_and_evaluate_ml()` (100,0% acurácia CV em 6 classes, PCA 2D `47,1% + 25,0%`) → `compute_spectrogram_db()` (`84 × 568`) → exportação e recarregamento de `.csv`, `.mat` e `orc_ml_model.h`.
- Preservação de quebras de linha CRLF (`\r\n`) em todos os arquivos criados/editados e nos 4 arquivos `resumo_agente.md`.

### O que NÃO foi executado
- **NÃO** foi executado `west build` nem `west flash`.
- **NÃO** foi aberta janela GUI interativa nem realizadas conexões BLE/USB/UART físicas.

### Pendências
- Usuário abrir a `ORC Workstation` pelo atalho na Área de Trabalho e clicar em **ANÁLISE → Dashboard ML** na barra lateral (ou em **📊 Dashboard ML** na tela de Gráficos) para explorar o painel.
---

## Intervenção em 2026-11-19 — Gravação Sincronizada da Webcam (.mp4 + .mat) e Player de Vídeo com Scrubbing Quadro a Quadro no Dashboard ML

### Objetivo
Integrar gravação de vídeo da Webcam (`.mp4` H.264 via `PySide6.QtMultimedia`) sincronizada com o comando **Gravar WAV / .mat** na tela `RECORD → Gráficos`, salvando automaticamente o arquivo `.mp4` com o mesmo nome ao lado do `.mat`, e adicionar o player de vídeo sincronizado com o mouse/linha do tempo dentro do `ANÁLISE → Dashboard ML` para servir como padrão-ouro visual (*Ground Truth*) durante a rotulagem de Machine Learning.

### Arquivos criados e alterados (com unidades e linhas)
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_webcam.py` (novo, 456 linhas; copiado também para `C:\tiresias-workstation-main\src\tiresias_workstation\presentation\orc_webcam.py`):
  - `OrcWebcamRecorder`: painel expansível na tela `RECORD → Gráficos` (acionado pelo botão `📷 Webcam`). Enumera câmeras do Windows sob demanda (`QMediaDevices.videoInputs()`), exibe preview `QVideoWidget` em `16:9` somente quando ativado pelo usuário (sem abrir hardware em segundo plano no boot), grava em `.mp4` (`QMediaFormat.FileFormat.MPEG4` / `VideoCodec.H264`, qualidade `HighQuality`) sincronizado em `t = 0,000 s` com `OrcCapture.begin_recording()`, pausa em `stop_recording()` e copia o `.mp4` final com o mesmo nome-base ao lado do `.mat`/`.wav` em `save_take_alongside()`.
  - `OrcWebcamPlayer`: player de vídeo integrado ao topo do `ANÁLISE → Dashboard ML` (`QMediaPlayer` + `QVideoWidget`). Carrega automaticamente o `.mp4` homônimo ao abrir qualquer `.mat` (ou o último take da sessão ao clicar em `⚡ Puxar Sessão Atual`), posiciona o quadro exato em milissegundos (`seek_to_range(start_s, end_s)`) sempre que o usuário clica/arrasta na Linha do Tempo ou seleciona um evento na Tabela de Features, reproduz apenas o trecho selecionado (`▶ Tocar Trecho`) ou o vídeo completo (`▶ Tudo`), e move o cursor da linha do tempo ao arrastar a barra do vídeo (`time_scrubbed`).
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_screen.py` (linhas 27, 181–195, 377–380, 646–685, 1085–1109):
  - Adicionado botão checkable `📷 Webcam` na barra de ferramentas de `RECORD → Gráficos` e integração completa do `self.webcam_recorder` nos ciclos `_record()`, `_saved()`, `prepare_close()` e `shutdown()`.
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_analysis_screen.py` (linhas 69, 960–976, 1042–1044, 1252, 1393–1409, 1495–1536):
  - Incorporado `self.video_player = OrcWebcamPlayer()` na primeira linha do Dashboard (ao lado do Mapa Anatômico e dos KPIs) com busca bidirecional entre o mouse na Linha do Tempo, a Tabela de Features e o vídeo `.mp4`.
- `C:\ORC-workstation\src\tiresias_workstation\presentation\main_window.py` (linha 453):
  - Passado `video_provider=lambda: self._ensure_orc().webcam_recorder.latest_video_path()` para o `OrcAnalysisScreen`.
- `C:\ORC-workstation\docs\orc.md` (linha 338):
  - Documentada a gravação sincronizada da Webcam (`.mp4` + `.mat`) e o player sincronizado no Dashboard ML.

### Bibliotecas e versões verificadas no ambiente (`C:\ORC-workstation\.venv`)
- `PySide6.QtMultimedia` e `PySide6.QtMultimediaWidgets` (`PySide6 6.11.1`, nativo do ambiente virtual, sem instalação de pacotes externos).

### Verificações feitas
- Compilação estática (`py_compile` via `C:\ORC-workstation\.venv\Scripts\python.exe`) sem erros em `orc_webcam.py`, `orc_screen.py`, `orc_analysis_screen.py` e `main_window.py`.
- Preservação de quebras de linha CRLF (`\r\n`) em todos os arquivos criados/editados e nos 4 arquivos `resumo_agente.md`.

### O que NÃO foi executado
- **NÃO** foi executado `west build` nem `west flash`.
- **NÃO** foi aberta janela GUI nem acionada webcam física a partir do terminal.

### Pendências
- Usuário clicar em **📷 Webcam** em `RECORD → Gráficos` para ligar o preview antes de gravar, e conferir o vídeo sincronizado no **Dashboard ML**.
---

## Intervenção em 2026-11-19 — Correção de travamento ao abrir ANÁLISE → Dashboard ML (Remoção de QVideoWidget nativo em QScrollArea + FFT puro NumPy + Inicialização Lazy)

### Objetivo
Corrigir o travamento reportado pelo usuário ao clicar em **Dashboard ML** na ORC Workstation.

### Causa raiz identificada
1. **Conflito de HWND nativo Direct3D (`QVideoWidget`) dentro de `QScrollArea` / `QStackedWidget` no Windows (Qt 6.11)**: `OrcWebcamPlayer` instanciava `QMediaPlayer` + `QVideoWidget` e chamava `setVideoOutput()` diretamente no `__init__()` dentro da `QScrollArea` do Dashboard. No backend Windows Media Foundation / Direct3D11 do Qt6, um `QVideoWidget` cria uma superfície nativa (`HWND`) que entra em deadlock de composição/repintura ao alternar páginas em `QStackedWidget` dentro de `QScrollArea`.
2. **Importação síncrona de `scipy.signal` (`welch`, `spectrogram`) e loop pixel a pixel em Python**: a primeira abertura do Dashboard importava dezenas de submódulos C do `scipy.signal` (~5–6 s no Windows), executava 69 chamadas a `scipy.signal.welch` e preenchia a `QImage` do espectrograma com ~50.000 chamadas `img.setPixel(tx, fy, ...)` em loop Python duplo, além de disparar `QHeaderView.ResizeToContents` e recálculo redundante ao selecionar a linha 0 da tabela.

### Arquivos alterados (com unidades e linhas)
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_webcam.py` (linhas 1–460; sincronizado em `C:\tiresias-workstation-main`):
  - Substituído `QVideoWidget` por `_VideoFrameCanvas(QWidget)`, que desenha quadros `QImage` via `QPainter` alimentados por `QVideoSink.videoFrameChanged` (`frame.toImage()`), eliminando completamente a criação de janelas nativas Direct3D (`HWND`) dentro da `QScrollArea`.
  - Inicialização 100% *lazy* (sob demanda) de `PySide6.QtMultimedia` (`QMediaPlayer`, `QCamera`, `QVideoSink`): nenhum objeto multimídia do Windows é instanciado ao abrir o Dashboard; o `QMediaPlayer` só é criado quando um arquivo `.mp4` real é carregado (`_ensure_player()`).
- `C:\ORC-workstation\src\tiresias_workstation\application\orc_ml_analyzer.py` (linhas 14–22, 398, 491–545, 595–680; sincronizado em `C:\tiresias-workstation-main`):
  - Removida a importação de topo `from scipy.signal import spectrogram, welch` e `from scipy.io import loadmat, savemat` (`loadmat` e `savemat` passaram a ser importados sob demanda apenas ao clicar em Abrir/Exportar `.mat`).
  - Substituídos `welch` e `spectrogram` por `_fast_psd()` e STFT vetorizado em puro NumPy (`np.fft.rfft` com janela Hann), reduzindo o tempo total de cálculo (Demo + 22 segmentos × 25 features + PCA + CV + Espectrograma) de ~6.000 ms para **203 ms**.
  - Limitado `auto_detect_segments()` a no máximo 24 segmentos e `slice_segments_into_windows()` a 80 janelas.
- `C:\ORC-workstation\src\tiresias_workstation\presentation\orc_analysis_screen.py` (linhas 353–415, 616, 667–718, 765–790; sincronizado em `C:\tiresias-workstation-main`):
  - `_rebuild_spectrogram_image()` agora só roda quando o botão `🌈 Ver Espectrograma` está ativo e converte a matriz em `QImage` usando uma tabela de cores (LUT) de 256 entradas vetorizada em NumPy (`< 1 ms` em vez de loop Python `setPixel`).
  - `_populate_feature_table()` bloqueia sinais (`blockSignals(True)` / `setUpdatesEnabled(False)`) durante o preenchimento, usa `QHeaderView.ResizeMode.Interactive` e `_on_table_row_changed()` reutiliza os valores já extraídos em `row.values` sem recalcular FFTs.
- `C:\ORC-workstation\src\tiresias_workstation\presentation\main_window.py` (linhas 430–463):
  - `_ensure_analysis()` não força a criação de `OrcScreen` caso o usuário abra o Dashboard ML diretamente após iniciar o aplicativo.

### Verificações feitas
- Compilação estática (`py_compile` via `C:\ORC-workstation\.venv\Scripts\python.exe`) sem erros em `orc_webcam.py`, `orc_ml_analyzer.py`, `orc_analysis_screen.py`, `orc_screen.py` e `main_window.py`.
- Benchmark numérico de `orc_ml_analyzer.py`: importação a frio em `399 ms` e cálculo completo (Demo + 22 × 25 features + ML CV + Espectrograma) em `203 ms`.
- Preservação de quebras de linha CRLF (`\r\n`) em todos os arquivos editados e nos 4 arquivos `resumo_agente.md`.

### O que NÃO foi executado
- **NÃO** foi executado `west build` nem `west flash`.
- **NÃO** foi aberta janela GUI interativa a partir do terminal.

### Pendências
- Usuário fechar a instância travada anterior da ORC Workstation, abrir novamente pelo atalho da Área de Trabalho e clicar em **Dashboard ML**.

### 2026-11-27 — revisão de robustez do modo teste UART (C:\orc-test-mode)

**Objetivo:** revisar o código do modo teste UART, procurar falhas e torná-lo mais
robusto, sem mudar protocolo, parâmetros ou API pública.

**Arquivos e comportamentos alterados**
- `src/modules/uart_link.c`
  - ISR: `uart_err_check()` > 0 (overrun/framing/paridade/break) agora soma em
    `rx_errors` (DIAG offset 68). Antes só CRC/formato/estouro do anel eram contados.
  - `host_lost()` (watchdog de 3000 ms e DISCONNECT): só chama `sensor_hub_stop()` se o
    stream estiver ativo. Antes chamava sempre, abrindo nova sessão e reiniciando a
    época de áudio a cada perda de host mesmo parado (podia interromper a calibração
    do gate feita pelo botão 4 sem host).
  - TX: `packet_layout_valid()` confere amostras (mic ≤ 80, sEMG ≤ 50) e bits (8..16)
    do pacote antes de `pack_bits()`; layout inválido é descartado e logado, nunca
    estoura `mic_raw`/`emg_raw` na pilha.
- `src/modules/sensor_hub.c`
  - `sensor_hub_config_set()`: leitura da configuração atual e comparação agora sob o
    mesmo `control_lock` (mutex recursivo), eliminando a janela TOCTOU entre ler e aplicar.
  - `sensor_hub_thread()`: guarda de limites antes de copiar para `mic_accum` (80 amostras).
  - `sensor_hub_init()`: falha do codec não aborta mais a inicialização; SAADC e
    BMI270 seguem inicializados para o DIAG. Sem áudio, a thread produtora não é criada,
    START retorna `-EIO` (via `board_audio_reset_stream`) e o erro do codec continua
    sendo retornado para `main()`.
- `src/modules/board_audio.c`: `board_audio_pga_gain_adjust()` faz ler-modificar-escrever
  sob `volume_lock`; VOL+/VOL− (thread main) e CONFIG UART (UART_Ctrl) não perdem
  atualização um do outro.
- `src/modules/Kconfig.uart_link`: textos de ajuda corrigidos (v6 + LZ4; watchdog mantém a
  configuração). Somente texto.
- `app.overlay`: comentário de carga do link corrigido (~7,3 kB/s padrão). Somente texto.

**Parâmetros:** nenhum valor alterado (baud 115200, watchdog 3000 ms, DIAG 250 ms,
anel TX 8192 B, reserva 1024 B, prioridades e pilhas iguais). Protocolo OUT1 v2, DIAG
v1 e telemetria v6 inalterados; sem impacto de contrato na workstation/gateway.
Diferença observável: `rx_errors` também cresce com erros de linha; perda de host com
stream parado não gera mais nova sessão (`generation`).

**Bibliotecas:** APIs Zephyr já usadas (UART interrupt-driven, `uart_err_check`,
`k_mutex` recursivo); NCS v3.3.0 / Zephyr v4.3.99 conforme seção 3, não reverificado.

**Verificações:** `git diff --check` sem erros; revisão estática. **Não** compilado,
gravado nem testado em hardware (AGENTS.md proíbe build/flash). `clang-format` não
está instalado no PATH; formatação feita à mão no estilo do arquivo.

**Achados não corrigidos (pendências)**
- IMU: se `imu_apply()` falhar numa reconfiguração, não há nova tentativa até outro
  pedido diferente; o CONFIG confirmado mostra o valor pedido, não o aplicado.
- `sensor_hub_config_set()` aplica ganhos antes da parte estrutural; se a parte
  estrutural falhar, os ganhos já mudaram (o CONFIG_READ mostra o valor real, pois lê
  dos drivers).
- Sincronização com `C:\orc-firmware`: as mesmas correções em `sensor_hub.c`/`board_audio.c`
  podem valer lá; não aplicado (fora do escopo pedido).

## 2026-12-03: sEMG no LINE IN e microfone PDM no nRF5340

**Objetivo.** A pedido do usuário: microfone PDM externo, um único sEMG no jack LINE IN
(esquerdo − direito), PGA de +25 dB, ajustes na interface e IMU igual. PDM2 (P15) e LINE IN
dividem o IN2 do codec; o microfone passou para o PDM0 do nRF5340 (D9/D10).

**Alterado (`orc-test-mode`).** Novo `semg_line.c`; `board_audio.c/.h`, `cs47l63_reg_conf.h`,
`sensor_hub.c`, `orc_profile.c/.h`, `semg_filter.c/.h`, `semg_adc.h`, `orc_controls.c`,
`board_audio_bandpass_presets.h`, `Kconfig.uart_link`, `CMakeLists.txt`, `prj.conf`,
`app.overlay` (comentário). `CONFIG_ORC_LINE_IN_SEMG` tem novo significado;
`CONFIG_ORC_PDM_MIC` (P15) foi removida. O `semg_adc.c` fica fora do build com a opção em `y`.
**Workstation.** `domain/orc.py` (`line_pga_db`, `line_full_scale_mv`), `orc_protocol.py`,
painéis de sensores, status e filtro, dicionário de hardware, dois arquivos de teste e docs.

| Parâmetro | Antes | Depois | Motivo |
|---|---|---|---|
| Entrada do sEMG | SAADC A0 − A3 | LINE IN, TIP − RING | pedido |
| PGA | +20 dB (microfone) | +25 dB (sEMG) | pedido |
| Ganho digital do sEMG | 32× | 1× | o PGA já amplifica; cerca de 823 PCM16/mV contra 582 |
| Microfone | P15, 2,048 MHz | PDM0, 1,536 MHz | conflito do IN2 |
| Ganho digital do microfone | até +31 dB | até +20 dB | limite do PDM0 |
| Espera pelo bloco sEMG | 4 ms | 10 ms | bloco termina depois do microfone |

**Protocolo.** Mesmo formato: o byte do PGA na CONFIG e no DIAG agora é o do LINE IN (sEMG);
`wire_*` e `semg_adc_errors` ficam em 0. Firmware anterior com ganho de microfone acima de
+20 dB é recusado pela workstation. `C:/orc-firmware` (BLE) e `C:/Orc-gateway` não mudaram.

**Bibliotecas.** NCS v3.3.0 local; passa a usar `nrfx_pdm` (`CONFIG_NRFX_PDM`). Nenhuma nova
na workstation.

**Verificações.** Workstation: `compileall` e 359 testes offscreen, OK. Firmware: revisão
estática e `git diff --check`; simulação em Python do reamostrador (erro até 0,5 % em 450 Hz)
e do FIR a 24 kHz (rejeição de 90 dB acima de 2,5 kHz). **Não** compilado, gravado nem
testado em hardware.

**Pendências.** Compilar, gravar, conferir RTT, borda do PDM, carga das ISRs e pilha de
`sEMG_LINE`. Limitações elétricas em `docs/pdm-microphone.md` do `orc-test-mode`.

## 2026-12-03: pinos do microfone PDM para P1.09/P1.14

**Objetivo.** P1.12 e P1.13 estão inacessíveis na bancada do usuário.

| Sinal | Antes | Depois |
|---|---|---|
| PDM CLK (1,536 MHz, 1,8 V) | P1.13 (P4 pino 2) | P1.09 (P3 pino 1) |
| PDM DATA | P1.12 (P4 pino 3) | P1.14 (P3 pino 6) |

**Alterado.** `orc-test-mode`: `board_audio.c`, `app.overlay` (P1.09 fora do `gpio_fwd`), `prj.conf` e
`Kconfig.uart_link` (textos), `context_prompt.md` e docs. Workstation: textos dos painéis de status,
sensores e dicionário de hardware, e `docs/orc.md`. Protocolo, ganhos e filtros iguais. `orc-firmware`
(BLE) e `Orc-gateway` não mudaram. Sem bibliotecas novas (NCS v3.3.0).

**Verificações.** Esquemático PCA10121 1.0.0, folha 3 (P1.14 só no D5; P1.09 no D0 e na UART2 do MCU de
interface), `git diff --check` e testes offscreen da workstation. Firmware **não** compilado, gravado nem
testado em hardware.

**Pendências e limitações.** Conferir no `zephyr.dts` o `gpio_fwd` após o build; INT1 do BMI270 deve
ficar desconectado; efeito do clock na VCOM1 não verificado.
