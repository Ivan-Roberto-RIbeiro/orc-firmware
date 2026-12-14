# Context prompt

Em uma conversa nova neste projeto, use `/contexto-ler`, ou copie o bloco
abaixo e cole. Para atualizar, use `/atualizar-contexto`.

```text
Você está trabalhando no firmware ORC Tiresias, modo teste UART, em
C:\orc-test-mode. Antes de agir, leia AGENTS.md, docs/ai-log.md (entrada do
topo), docs/uart-test-mode.md e, se precisar de hardware/protocolo,
docs/contexto-tecnico.md. Confira no repositório o que este texto afirma; ele
pode estar desatualizado.

PROJETO
Firmware Zephyr/NCS v3.3.0 para a nRF5340 Audio DK (PCA10121, target
nrf5340_audio_dk/nrf5340/cpuapp). Clone de C:\orc-firmware em que a telemetria
BLE foi trocada por UART: microfone (CS47L63/I2S, cadeia ECO 2 kHz ou
Precision 4 kHz), sEMG L-R (SAADC 12 bits, P0.04/A0 e P0.07/A3, TIMER0 16 MHz)
e IMU BMI270 (polling 25/50/100 Hz) vão em pacotes v6 de 20 ms, empacotados em
bits com LZ4, em quadros "OUT1" + CRC32 na uart0 (VCOM0 do J-Link, 115200 8N1).
CONFIG ajusta ganhos, taxas e bits; DIAG v2 (96 B a cada 250 ms) mostra cada
sensor e fio. CONFIG_BT=n e net core vazio. Projetos irmãos: C:\ORC-workstation
(receptor "ORC · UART modo teste"), C:\orc-firmware (BLE), C:\Orc-gateway.

ESTRUTURA
src/modules/uart_link.c/.h      transporte, protocolo, watchdog, DIAG, telemetria v6
src/modules/sensor_hub.c/.h     sessão/geração, mic, IMU, sEMG, config dos sensores
src/modules/orc_profile.c/.h    perfis ECO/Precision e configuração v1 (16 B)
src/modules/semg_adc.c/.h       SAADC + timer, ganho L-R, estatísticas
src/modules/board_audio.c/.h    codec, I2S, FIR, PGA e ganho digital IN2L
src/modules/orc_controls.c/.h   botões (VOL-, VOL+, B4 gate, B5 zero IMU), Mahony
app.overlay, prj.conf, sysbuild.conf, src/modules/Kconfig.uart_link
docs/ (docs/ai-log.md registra as intervenções de IA)

REGRAS
- Siga o AGENTS.md: nunca rodar west build, cmake, ninja, flash ou testes de
  hardware; o desenvolvedor faz isso. Checagens permitidas: git diff --check,
  clang-format (não instalado no PATH em 2026-11-27), rg/sed/git diff.
- Preserve estilo Zephyr, APIs públicas e mudanças alheias da worktree.
- Registre toda intervenção no topo de docs/ai-log.md e atualize os docs
  afetados. Não declare teste não executado.
- Mudança de protocolo exige sincronizar a workstation (adapters/orc_uart.py,
  docs/orc.md) ou registrar a sincronização pendente.
- Pinos SAADC e I2C1 da Audio DK são de 1,8 V: nunca passar de 2,1 V.
- Skills do projeto: /contexto-ler e /atualizar-contexto.
- Responda em português.

ESTADO (2026-12-02)
- Branch main, ahead 1 / behind 1 de origin/main. Último commit a268beb
  "IMU + MIC + EMG". Modo UART inteiro está sem commit (uart_link.c,
  Kconfig.uart_link e docs novos não rastreados; sensor_hub, semg_adc,
  orc_profile, board_audio, orc_controls, prj.conf, app.overlay modificados).
- 2026-12-02: pinos do sEMG corrigidos em app.overlay (NRF_SAADC_AIN1/AIN5 ->
  AIN0/AIN3, ou seja P0.04/A0 e P0.07/A3; antes eram amostrados P0.05, o Botão 5,
  e P0.26). Mesma correção em C:\orc-firmware e rótulos na workstation. Não
  compilado nem gravado; os zephyr.dts em build/ são anteriores.
- 2026-12-02: IMU não reconhecida após a correção da UART; causa não
  determinada. orc_diag.log do dia mostrou dk_rx_errors=0 e corrupt=0.
- 2026-11-27: revisão de robustez (erros de linha UART no DIAG, STOP só com
  stream ativo, validação do layout no TX, CONFIG sob lock único, init sem
  abortar IMU/SAADC se o codec falhar, PGA sob lock). Só git diff --check;
  não compilado, não gravado.
- 2026-12-01: UART instável (conecta/desconecta). Log da workstation mostrou
  perda só no RX do DK (dk_rx_errors sobe, 0 corrompidos DK->PC). Causa provável:
  ISR do I2S (FIR em int64, CPU 64 MHz) na mesma prioridade da UART -> overrun RX.
  Correção: uart0 com prioridade de IRQ 0 em app.overlay. Não compilado/gravado.
- resumo_agente.md foi substituído por este arquivo, docs/contexto-tecnico.md
  e docs/ai-log.md.
- O modo teste nunca foi compilado nem validado em hardware por agente.
- 2026-12-02: com os pinos novos (build das 13:05), o sEMG entrega cerca de 1,2 s
  após o primeiro START e para; microfone, IMU e UART seguem. Causa não
  determinada. semg_adc.c ganhou um aviso RTT de diagnóstico, ainda não
  compilado. A workstation ganhou passa-banda só no gráfico do sEMG.
- 2026-12-02: RTT confirmou conversão do SAADC que não termina (timer segue).
  semg_adc.c agora limita a espera (2 ms), registra 'SAADC preso:' e aborta. Não
  compilado. Causa da conversão presa não determinada.
- 2026-12-02: semg_filter.c/.h (passa-banda 20-450 Hz + notch 60 Hz no DK, antes do
  ganho, comandos UART 0x0D/0x0E) adicionado, não compilado. orc_diag.log mostra fios
  L (0..436) e R (0..33) encostando em 0 V e saturação de ~45% das amostras:
  suspeita de falta de polarização na entrada analógica.
- 2026-12-02: usuário confirmou eletrodos ligados direto em A0/A3, sem front-end.
  Falta amplificador de sEMG com saída centrada em ~0,9 V (máx. 1,8 V).
- 2026-12-02: ganho padrão do sEMG 100x -> 63x (+36 dB). RTT do usuário confirma filtros
  no DK rodando e conversões presas do SAADC recuperadas por 1 aborto (4 a 14 blocos
  perdidos por 5 s). Hipótese não confirmada: o driver refaz o modo e o START a cada
  amostra. Testar configurando o SAADC uma vez por sessão.
- 2026-12-02: ligada a polarização interna VDD/2 em A0/A3 e aquisição de 20 us
  (semg_adc.c, app.overlay). Eletrodo de referência fora do GND. Não compilado.
  Conferir fios L/R perto de 1024 códigos.
- 2026-12-02 (depois): polarização interna removida; referência do eletrodo no GND.
- 2026-12-02: polarização aparece no diag (R ~955), mas o SAADC preso continuou
  (9 de 26 janelas). semg_adc.c agora lê o SAADC direto, sem driver por amostra.
  Não compilado. Validar semg_adc_errors=0.
- 2026-12-02: gate por RMS no sEMG (semg_filter.c, depois do ganho, comandos UART
  0x0F/0x10, desligado no boot, limiar 3520 PCM16, janela/retenção 100 ms).
  Workstation sincronizada. Não compilado.
- 2026-12-02: CONFIG_ORC_LINE_IN_SEMG=y: LINE IN (TIP - RING) no canal do microfone com
  os filtros e o gate do sEMG. Não compilado. Eletrodos: P14 5, 4 e 6 (era anotado 3; o RING é o 4).
- 2026-12-03: CONFIG_ORC_LINE_IN_SEMG=n (prj.conf e padrão): LINE IN volta ao microfone
  (TIP, 100-600 Hz no ECO). sEMG A0/A3 inalterado. Não compilado.
- 2026-12-03: CONFIG_ORC_LINE_IN_SEMG=y (novo significado): sEMG no jack LINE IN (TIP - RING, PGA
  +25 dB, semg_line.c) no canal sEMG; microfone PDM no PDM0 (P1.09 CLK, P1.14 DATA). P15 não usado.
  Workstation sincronizada. Ver docs/pdm-microphone.md. Não compilado.
- 2026-12-03: dado do mic PDM de P1.14 para P1.01 (D4, P3 pino 5); clock segue em P1.09. No P4
  o usuário só consegue usar P1.02/P1.03 (IMU). A build/ em disco (09:13) está com
  CONFIG_ORC_LINE_IN_SEMG desligado: sem PDM. Recompilar do zero. Não compilado.
- 2026-12-03: notch do sEMG no DK passou de 60 Hz para 60..540 Hz (9 notches de 6 Hz, mesma flag,
  protocolo igual). Só simulado em Python sobre gravação real. Não compilado.

PENDÊNCIAS
- Compilar/gravar os notches 60..540 Hz, conferir o repouso e a carga da thread sEMG_LINE e
  reajustar o limiar do gate. C:\orc-firmware (BLE) não recebeu os harmônicos.
- Compilar/gravar o firmware sEMG LINE IN + mic PDM; conferir RTT e sinal.
- Compilar/gravar o gate do sEMG e ajustar o limiar com repouso e contração.
- Compilar/gravar os filtros no DK; conferir no painel a faixa dos fios e decidir a
  polarização (cerca de 0,9 V) ou o amplificador de entrada do sEMG.
- Gravar o semg_adc.c com a recuperação, conferir se o sEMG continua e coletar as
  linhas 'SAADC preso:' e 'SAADC liberado' (ou 'nao respondeu') do RTT. Depois
  levar a correção para C:\orc-firmware.
- Recompilar e gravar com os pinos novos; conferir entradas 0 e 3 no zephyr.dts
  e os fios L (A0) e R (A3) no painel de status. P0.04 também é o Botão 3: não
  pressionar com o sEMG ligado.
- IMU não reconhecida: obter o texto da linha "IMU BMI270" do painel, o CHIP_ID
  no RTT e testar com religamento completo da alimentação.
- O canal 2 do sEMG é sempre zero (só L-R no canal 1); decidir se precisa mudar.
- Validar a correção de 01/12: dk_rx_errors e responses_missed em 0 no
  orc_diag.log com stream ativo (ECO e Precision); depois retestar 1 Mbaud.
- Usuário compilar e gravar o modo UART e validar com a workstation
  (HELLO, START, DIAG, CONFIG, orçamento do link a 115200 baud).
- IMU: falha de imu_apply() numa reconfiguração não é repetida, e o CONFIG
  confirma o valor pedido, não o aplicado.
- sensor_hub_config_set() aplica ganhos antes da parte estrutural; se ela
  falhar, os ganhos já mudaram.
- O painel de status da workstation ainda usa x100 nos limiares de saturação
  do sEMG.
- Avaliar levar as correções de sensor_hub.c/board_audio.c para C:\orc-firmware.
- Validar em hardware os dois sEMGs, qualidade/saturação do mic e vazão.
- Trechos históricos desatualizados em docs/semg-ble-test.md e
  docs/orc-multimode.md (ver docs/contexto-tecnico.md, seção 13).
```
