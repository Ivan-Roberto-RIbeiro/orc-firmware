# Modo teste UART (ORC Tiresias)

Repositório: `C:\orc-test-mode` (clone de `C:\orc-firmware`). Criado em 07/11/2026.
Estado: **implementado em código, não compilado, não gravado, não testado em
hardware.**

## Objetivo

Validar os sensores na bancada sem BLE. Pacotes **v6 autodescritivos** de 20 ms
trafegam por UART, com amostras empacotadas em bits e LZ4 por bloco. O quadro
CONFIG ajusta, para cada sensor, ganhos, taxa de amostragem e número de bits.
Um quadro de diagnóstico (DIAG) informa o estado de cada sensor e de cada
fio/canal sEMG para o painel da workstation.

## Ligação física

| Item | Valor |
|---|---|
| Periférico | `uart0` do app core (alias DT `orc-uart`) |
| Pinos | TX `P1.05`, RX `P1.04` (definidos pelo board, sem fio externo) |
| Caminho até o PC | MCU de interface J-Link da Audio DK → **VCOM0** no USB de debug |
| Nível elétrico | domínio interno de 1,8 V da placa; nada é ligado a pinos externos |
| Formato | **115 200 baud**, 8N1, sem controle de fluxo |
| Logs | continuam em RTT (`CONFIG_UART_CONSOLE=n`); a UART é exclusiva do protocolo |

O net core usa a sua própria `uart0` em P1.08/P1.09 (VCOM1). Por isso a
workstation precisa abrir a **VCOM0**; o HELLO recusa a porta errada.

Em 07/11/2026, a 1 Mbaud a workstation recebia "Resposta UART expirou"; o modo passou
para 115 200 baud, a taxa padrão da VCOM do J-Link (11 520 B/s em 8N1). Com a
configuração padrão (mic 2 kHz/8 bits, sEMG 1,5 kHz/12 bits) a carga sem LZ4 é de
~7,3 kB/s (~63 %). Configurações maiores podem não caber; a workstation mostra a
estimativa antes de aplicar (ver "Orçamento do link").

## Seleção do modo (Kconfig)

| Símbolo | Valor | Efeito |
|---|---|---|
| `CONFIG_ORC_UART_LINK` | `y` (`prj.conf`) | compila `src/modules/uart_link.c`; exclui `ble_telemetry.c` |
| `CONFIG_SERIAL`, `CONFIG_UART_INTERRUPT_DRIVEN`, `CONFIG_CRC` | `y` | dependências (só `depends on`; `select CRC` gerava laço com `UART_MCUMGR`) |
| `CONFIG_ORC_UART_LINK_TX_BUFFER_SIZE` | 8192 B | anel de TX; quadro inteiro é descartado e contado se não couber. A telemetria nunca usa os últimos 1024 B (`UART_TX_CONTROL_RESERVE`), reservados a respostas e DIAG |
| `CONFIG_ORC_UART_LINK_WATCHDOG_MS` | 3000 ms | sem quadros do host → STOP (a configuração dos sensores é mantida) |
| `CONFIG_ORC_UART_LINK_DIAG_PERIOD_MS` | 250 ms | período do DIAG não solicitado |

**Sem Bluetooth:** `CONFIG_BT=n` em `prj.conf` e `SB_CONFIG_NETCORE_EMPTY=y` em
`sysbuild.conf` (o net core recebe imagem vazia, sem controlador BLE). A DK não
anuncia BLE neste modo. Para BLE, use `C:\orc-firmware`.

**IMU:** somente polling (25/50/100 Hz, padrão 50 Hz; `CONFIG_BMI270_TRIGGER_NONE=y`,
sem `irq-gpios` no overlay; P1.14 livre).

## Quadro (protocolo `OUT1` v2)

Little endian:

```
"OUT1" | kind u8 | request u16 | length u16 | payload[length] | crc32 u32
```

`crc32` = IEEE 802.3 (`crc32_ieee()` no Zephyr, `zlib.crc32` no Python) sobre
magic..payload. O cabeçalho tem o mesmo formato do gateway (`OGW1`), mas o
magic é diferente, então um quadro de um nunca é aceito pelo outro.
Payload ≤ 320 B (DK → PC) e ≤ 32 B (PC → DK). A v2 (HELLO `…\x02`) introduziu a
telemetria v6 e os pedidos CONFIG; a workstation recusa firmware v1.

### Pedidos do PC (resposta = `kind | 0x80`, mesmo `request`, payload = `status i16` + dados)

| kind | Nome | Payload | Dados da resposta |
|---|---|---|---|
| 0x01 | HELLO | — | `"ORC-UART"` + versão `0x02` |
| 0x03 | CONTROL_WRITE | `[0x01]` START, `[0x02]` STOP, `[0x03, perfil]` (perfil = cadeia do mic) | — |
| 0x04 | CONTROL_READ | — | 20 B no layout GATT de controle; `[4]` = 6, `[5]` = 20 ms, `[10]`/`[11]` = bits mic/sEMG, `[12]`/`[13]` = amostras por pacote, `[14..15]` = taxa da IMU |
| 0x05 | DISCONNECT | — | STOP (mantém a configuração) |
| 0x06 | FEATURES_READ | — | 8 B, igual à característica `…def3` |
| 0x07 | SETTINGS_READ | — | 12 B, igual à característica `…def4` |
| 0x08 | SETTINGS_WRITE | 8 B, igual à escrita GATT | — |
| 0x09 | DIAG_READ | — | último DIAG (96 B, v2) |
| 0x0A | PING | — | — (mantém o watchdog) |
| 0x0B | CONFIG_READ | — | 16 B, configuração v1 (abaixo) |
| 0x0C | CONFIG_WRITE | 16 B, configuração v1 | 16 B confirmados; `-EBUSY` durante o stream se algo além dos ganhos mudar |

`status` = 0 ou `-errno` do Zephyr (`-16` EBUSY, `-22` EINVAL, `-134` ENOTSUP).
Um erro de status **não** derruba o link.

### Eventos do DK (`request = 0`)

| kind | Nome | Conteúdo |
|---|---|---|
| 0x90 | TELEMETRY | pacote v6 (abaixo), blocos LZ4 ou raw |
| 0x92 | DIAG | DIAG v2, 96 B, a cada 250 ms, inclusive com o stream parado |

### Configuração dos sensores v1 (16 bytes, little endian)

| Offset | Tipo | Campo | Faixa | Quando muda |
|---|---|---|---|---|
| 0 | u8 | versão = 1 | | |
| 1 | u8 | bits do microfone | 8..16 | parado |
| 2 | u16 | taxa do microfone (Hz) | 2000 (cadeia ECO) ou 4000 (cadeia Precision) | parado |
| 4 | u8 | PGA analógico IN2L (dB) | 0..29 (VOL+/VOL− também) | a qualquer momento |
| 5 | i8 | ganho digital IN2L_VOL (dB) | −20..+31 | a qualquer momento |
| 6 | u8 | bits do sEMG | 8..16 | parado |
| 7 | u8 | taxa da IMU (Hz) | 25, 50, 100 | parado |
| 8 | u16 | taxa do sEMG por canal (Hz) | 250..2500, múltiplo de 50 | parado |
| 10 | u16 | ganho digital de (L − R) (×) | 1..1000 (padrão 32 = +30 dB) | a qualquer momento |
| 12 | u8 | faixa do acelerômetro (±g) | 2, 4, 8, 16 | parado |
| 13 | u8 | reservado = 0 | | |
| 14 | u16 | faixa do giroscópio (±°/s) | 125, 250, 500, 1000, 2000 | parado |

Padrão no boot: mic 2000 Hz/8 bits, PGA +25 dB (LINE IN), digital 0 dB; sEMG 1500 Hz/12 bits ×1;
IMU 50 Hz ±8 g ±1000 °/s. A configuração é volátil e se perde ao reiniciar a DK.
Qualquer mudança que não seja de ganho cria uma nova sessão (geração). Se o mic
mudar de cadeia, o gate é desligado e precisa ser recalibrado (botão 4).

- **sEMG no LINE IN e mic PDM** (`CONFIG_ORC_LINE_IN_SEMG=y`, desde 2026-12-03): o PGA é do sEMG
  (padrão +25 dB, sEMG ×1) e o ganho digital é do microfone (−20..+20 dB). Ver
  [pdm-microphone.md](pdm-microphone.md). Os itens abaixo valem com a opção em `n`.
- **Mic** (LINE TIP): o PGA e o IN2L_VOL ficam no registrador 0x4068 do CS47L63 (IN2L_VOL
  0x80 = 0 dB, 0,5 dB/LSB). Os bits são quantizados a partir do PCM16 filtrado, com
  arredondamento simétrico e saturação (8 bits = o PCM8 anterior).
- **sEMG**: o TIMER0 distribui `16 MHz / taxa` ticks com acumulador de resto. Cada
  bloco de 20 ms tem exatamente 320 000 ticks; o ajuste fino de fase com o áudio é o
  mesmo de antes. A resolução do SAADC não depende desta configuração. Só o
  canal 1 (L − R) é enviado.
- **IMU**: ODR do acelerômetro = taxa; giroscópio = 2× taxa com OSR2. As faixas
  mudam só a escala interna do driver (saída em unidades SI). A thread da IMU aplica
  a mudança entre leituras. O BMI270 tem 16 bits fixos.

### Telemetria v6

```
cabeçalho 32 B | layout 8 B | bloco mic | bloco sEMG
```

- Cabeçalho: mesmo layout do v4 com yaw (`'T','S'`, versão **6**, flags, seq,
  captured_ms, semg_first, mic raw u16, sEMG raw u16, mic wire u16, sEMG wire u16,
  pitch i8, idade u8, roll i16, yaw i16, sessão u16). Os tamanhos "raw" são os bytes
  empacotados antes do LZ4.
- Layout: `versão=1, block_ms=20, mic_amostras (40|80), mic_bits, semg_amostras
  (5..50), semg_bits, semg_canais=1, imu_hz`.
- Blocos: valores com sinal de N bits, empacotados LSB primeiro (fluxo de bits
  little endian). Cada bloco usa LZ4 (flags b4 mic, b5 sEMG) só quando fica menor
  que o raw. O estado do LZ4 é estático (16 KB de RAM), e não fica na pilha.
- Um pacote cobre sempre 20 ms. A 4 kHz ele junta dois blocos de captura de 40
  amostras; uma falha de captura descarta o pacote parcial.

### Orçamento do link (115 200 baud, 8N1 = 11 520 B/s)

Estimativa sem LZ4 = 50 × (13 + 32 + 8 + mic + sEMG) + DIAG (4 × 109, v2) + PING, com
mic = ⌈taxa/50 × bits / 8⌉ e sEMG = ⌈taxa/50 × bits / 8⌉. Exemplos:

| Configuração | Carga sem LZ4 |
|---|---|
| mic 2 kHz/8 b, sEMG 1,5 kHz/12 b (padrão) | ~7,3 kB/s (63 %) |
| mic 2 kHz/12 b, sEMG 2 kHz/12 b | ~9,0 kB/s (78 %) |
| mic 4 kHz/8 b, sEMG 1,5 kHz/12 b | ~9,3 kB/s (80 %) |
| mic 4 kHz/16 b, sEMG 2,5 kHz/16 b | ~16,0 kB/s (139 %): não cabe |

Acima de 100 %, o anel TX descarta pacotes inteiros (contados em `tx_dropped` e
como "Perdidos" na workstation). O LZ4 ajuda pouco em sinais com ruído.

### DIAG v2 (96 bytes)

Os bytes 0..71 são o layout do DIAG v1 (72 bytes), sem mudança; o byte 0 passou a valer 2.
A workstation aceita v1 (firmware antigo) e v2.

| Offset | Tipo | Campo |
|---|---|---|
| 0 | u8 | versão = 1 |
| 1 | u8 | flags: b0 streaming, b1 Precision, b2 codec pronto, b3 SAADC pronto, b4 SAADC rodando, b5 IMU presente, b6 IMU válida (≤100 ms), b7 sEMG simulado |
| 2 | u32 | uptime (ms) |
| 6 | u16 | janela (ms) desde o DIAG anterior |
| 8 | u8 | PGA do microfone (dB, 0..29) |
| 9 | u8 | flags do gate (byte 1 de `orc_controls_status`) |
| 10 | u16 | blocos de áudio de 40 amostras na janela |
| 12 | u16 | falhas de captura de áudio na janela |
| 14 | u16 | pico do microfone, \|PCM16\| (filtrado, antes do gate) |
| 16 | u16 | RMS do microfone, PCM16 |
| 18 / 20 | u16 | leituras válidas / inválidas da IMU na janela |
| 22 / 24 / 26 | i16 | pitch / roll / yaw (°) |
| 28 | u16 | idade da IMU (ms), 0xFFFF = sem leitura |
| 30 | u16 | amostras SAADC na janela (0 com stream parado) |
| 32 / 34 | u16 | falhas de conversão / blocos sEMG descartados |
| 36 / 38 / 40 | u16 | fio **L** (A0/P0.04): código atual / mín / máx; 0 desde 02/12 (não lido) |
| 42 / 44 / 46 | u16 | fio **R** (A3/P0.07): idem |
| 48 | i16 | (L−R)×ganho atual, PCM16 |
| 50 | u16 | pico \|(L−R)×ganho\| |
| 52 | u16 | amostras saturadas em ±32767 |
| 54 | u16 | blocos descartados por fila cheia (slab) |
| 56 / 60 | u32 | quadros TX / quadros TX descartados (acumulado desde o reset) |
| 64 / 68 | u32 | quadros RX válidos / erros RX (total: CRC, formato, overflow do anel, erro de linha UART: overrun/framing/paridade/break) |
| 72 | u32 | overrun da UARTE (bit OVERRUN do ERRORSRC): DMA de RX de 1 byte rearmado tarde, perda no DK |
| 76 | u32 | outros erros de linha (framing, paridade ou break) |
| 80 | u32 | quadros do host recusados pelo CRC32 |
| 84 | u32 | erros de formato (comprimento > 32 B ou buffer do parser cheio de lixo) |
| 88 | u32 | anel RX (512 B) cheio |
| 92 | u32 | bytes recebidos pela UARTE (módulo 2³²) |

Os campos 72..95 são acumulados desde o reset. Um erro de linha que tenha overrun e framing ao
mesmo tempo conta uma vez em 68 e uma vez em 72 e em 76. Para localizar perdas no sentido
PC → DK, compare o crescimento de 92 com os bytes escritos pelo PC (`pc_tx_bytes` na linha
`UART link` da workstation): menos bytes sem overrun = perda antes do nRF (J-Link/USB);
overrun crescendo = a ISR de RX do DK atrasou.

Para converter um código em tensão no pino: `V = código × 3,6 / 4096`. O ganho
Os códigos por fio usam ganho 1/6 com referência de 0,6 V. Como os pinos estão
limitados a 1,8 V (VDD), um código ≥ 2048 indica tensão no limite do VDD.

## Arquivos

- `src/modules/uart_link.c/.h`: transporte, protocolo, watchdog, DIAG, telemetria
  v6 (empacotamento de bits + LZ4) e CONFIG.
- `src/modules/orc_profile.c/.h`: perfis em tempo de execução, configuração v1
  (validação, codificação e decodificação).
- `src/modules/board_audio.c/.h`: `board_audio_set_digital_gain()` (IN2L_VOL).
- `src/modules/Kconfig.uart_link`: opções acima (incluído pelo `Kconfig` raiz).
- `src/modules/semg_adc.c/.h`: janela de diagnóstico `semg_adc_stats_take()`,
  que só lê os valores e não altera amostras; taxa genérica e
  `semg_adc_set_gain()`.
- `src/modules/sensor_hub.c/.h`: `sensor_hub_diag_take()`, com contadores de
  IMU e áudio, pico/RMS do microfone e descartes; `sensor_hub_config_get/set()`,
  reconfiguração da IMU e pacotes de 20 ms. O slab tem 50 pacotes (1 s).
- `src/main.c`, `src/bluetooth/CMakeLists.txt`, `src/modules/CMakeLists.txt`,
  `prj.conf`, `app.overlay`: seleção do modo e `uart0` a 115 200 baud.

## Workstation

Receptor **"ORC · UART modo teste"** em Devices (`adapters/orc_uart.py`). Em
ORC → Configuração fica a área **Sensores** (`presentation/orc_sensor_config_panel.py`),
com Microfone, sEMG e IMU. Em ORC → Gráficos ficam o painel *Status dos sensores e
canais* e a linha de **bit rate do link**. Detalhes em
`C:\tiresias-workstation-main\docs\orc.md`.

## Robustez (revisão de 27/11/2026)

- Perda do host (watchdog ou DISCONNECT) só para um stream **ativo**; parado, nada muda
  (sem nova sessão, sem reiniciar a época de áudio nem a calibração do gate).
- Pacote com layout fora dos limites (mic > 80 amostras, sEMG > 50, bits fora de 8..16) é
  descartado no TX antes do empacotamento.
- Falha do codec na inicialização não impede SAADC e BMI270: o DIAG continua mostrando
  IMU e fios sEMG (codec pronto = 0); START retorna erro.
- CONFIG_WRITE compara e aplica sob o mesmo lock; VOL+/VOL− e CONFIG não perdem ajustes de PGA.

## Prioridade de IRQ da UART (01/12/2026)

`uart0` usa prioridade de IRQ **0** (`interrupts = <8 0>` em `app.overlay`); I2S0,
SAADC e TIMER0 ficam em 1. Motivo: no modo interrupt-driven o UARTE recebe um byte
por ENDRX e só volta a receber por DMA quando a ISR dispara STARTRX; nesse intervalo
apenas a FIFO interna, de poucos bytes (~0,35–0,5 ms a 115 200 baud), segura a linha.
A ISR do I2S filtra 64 amostras a cada 1,33 ms (FIR de 385 taps + estágio de 321 taps
em 64 bits, CPU a 64 MHz) e, na mesma prioridade, atrasava a ISR da UART além disso:
overrun no sentido PC → DK, quadros do host perdidos (`rx_errors` do DIAG) e respostas
expiradas na workstation. O sentido DK → PC (DMA) não é afetado. Sem ZLI
(`CONFIG_ZERO_LATENCY_IRQS=n`), a prioridade 0 continua mascarada por `irq_lock` e
spinlocks. A falha a 1 Mbaud (07/11/2026) tem provavelmente a mesma causa.

## Limitações conhecidas

- Este clone **só compila o modo UART**: `ble_telemetry.c` (v4/v5) e
  `semg_sim.c` não acompanham os perfis de tempo de execução. Para BLE, use
  `C:\orc-firmware`.
- O painel de status ainda considera ×100 nos limiares de saturação do sEMG.
- Sem controle de fluxo: a perda de bytes aparece como erro de CRC, como
  sequência faltando nos pacotes e nos contadores do DIAG.
- O SAADC só amostra durante o stream, então o fio L/R aparece "parado" antes do Play.
- 1 Mbaud não funcionou na VCOM (07/11/2026), provavelmente pela latência de IRQ descrita
  acima (corrigida em 01/12/2026, ainda não testada); está em 115 200. Para aumentar, altere
  `current-speed` e `BAUD` em `adapters/orc_uart.py` juntos e teste com `scripts/orc_uart_probe.py`.
  Se falhar, reduza `current-speed` em `app.overlay` para 460800 (ECO e
  Precision ainda cabem) e o baud em `_SerialWorker`.

## Filtros sEMG no DK (SEMG_FILTER, 2026-12-02)

| Comando | Código | Payload |
|---|---|---|
| `SEMG_FILTER_READ` | `0x0D` | resposta de 6 bytes |
| `SEMG_FILTER_WRITE` | `0x0E` | 6 bytes, resposta com os valores confirmados; permitido com stream ativo |

Payload v1 (little-endian): `version=1`, `flags` (bit0 passa-banda, bit1 notches da rede),
`low_hz` u16, `high_hz` u16, com `1 <= low < high <= 1249`. Padrão no boot: os dois
filtros ligados, 20-450 Hz; o valor não persiste ao resetar. Passa-banda = passa-alta
e passa-baixa Butterworth de 4ª ordem; notches IIR em 60 Hz e harmônicos até 540 Hz, cada um com 6 Hz a −3 dB (desde 2026-12-03; antes só 60 Hz). Corte em 0,49 da taxa ou acima
é omitido. Os filtros atuam em (L - R) antes do ganho e alteram o sinal transmitido.
Firmware anterior responde `-ENOTSUP`. `HELLO` continua na versão 2 e `CONFIG` v1 não mudou.

## Referência do sEMG no GND, sem polarização interna

A polarização interna VDD/2 do SAADC foi removida em 02/12 a pedido do usuário. Ligação:
E1 em A0, E2 em A3 e eletrodo de referência no GND da DK. O nível das entradas vem só da
referência.

Limite: o pino não é especificado abaixo de 0 V. Meia onda em que o fio fica negativo em
relação ao GND pode ser distorcida; o modo diferencial não desloca a tensão no pino. Com
eletrodos no corpo, use o notebook só na bateria, sem nada ligado à rede. Não compilado nem
testado em hardware.

## sEMG diferencial por hardware (2026-12-02)

| Item | Antes | Depois |
|---|---|---|
| Medida | A0 e A3 single-ended, subtração por software (~22 µs entre elas) | A0 − A3 no SAADC, simultânea |
| Ganho / faixa | 1/6, 0..3,6 V | 4, ±150 mV entre A0 e A3 |
| Resolução | 12 bits, 0,88 mV/código | 14 bits, 0,018 mV/código |
| Média por amostra | nenhuma | 16 conversões até 1500 Hz, 8 acima (burst), TACQ 10 µs |
| Códigos por fio no DIAG | toda amostra | não lidos: sempre 0 (layout mantido) |

A escala de saída por milivolt não mudou: o ganho digital tem o mesmo significado. `saturações`
no DIAG também conta o corte da entrada (|A0 − A3| ≥ 150 mV). Espera ativa ~200 µs/amostra até
1500 Hz e ~100 µs acima (estimado: ~30 % de CPU a 1500 Hz, ~25 % a 2500 Hz). A troca de entrada
para ler cada fio perturbava as amostras (pente de 50 Hz medido em 02/12 22:08), por isso foi
removida. Não compilado nem testado em hardware.

## Leitura direta do SAADC

Desde 02/12 o driver do Zephyr só configura e calibra o SAADC; depois `semg_adc.c`
lê a entrada diferencial por espera ativa, com a IRQ do SAADC desligada. Nenhum outro código
deve usar `adc_read()`. Falhas aparecem no RTT como `SAADC sem resposta a START|SAMPLE`
(no máximo a cada 5 s) e em `semg_adc_errors`. Não testado em hardware.

## Gate RMS do sEMG (SEMG_GATE, 2026-12-02)

| kind | Nome | Payload |
|---|---|---|
| `0x0F` | `SEMG_GATE_READ` | resposta de 4 bytes |
| `0x10` | `SEMG_GATE_WRITE` | 4 bytes, resposta com os valores confirmados; permitido com stream ativo |

Payload v1 (little endian): `versão=1 u8 | flags u8 (b0 ligado) | limiar u16`. O limiar é o
RMS em PCM16 **depois do ganho**, 1..32767. No boot: desligado, 3520 (220 em PCM12); o
valor não persiste ao resetar. Janela causal de 100 ms (amostras anteriores ao início da
sessão contam como zero) e retenção de 100 ms. Fechado, o DK envia zeros: o sinal
transmitido e gravado perde o trecho, e contrações fracas e o início de cada contração
são cortados. Os campos `diff_*` do DIAG continuam antes do gate. Firmware sem estes
comandos responde `-ENOTSUP`.

## LINE IN como segundo sEMG (2026-12-02)

**Substituída em 2026-12-03**: `CONFIG_ORC_LINE_IN_SEMG=y` agora põe o sEMG do LINE IN no canal sEMG
(PGA +25 dB) e o microfone PDM em P1.09/P1.01; ver [pdm-microphone.md](pdm-microphone.md).
O texto abaixo é histórico (o RING é o pino 4 do P14, não o 3).

`CONFIG_ORC_LINE_IN_SEMG=y` troca o microfone por um sEMG no LINE IN, como
referência para comparar com A0/A3. Não compilado, gravado nem testado.

| Item | A0/A3 (SAADC) | LINE IN (codec CS47L63) |
|---|---|---|
| Eletrodos | A0 e A3 | TIP (P14 pino 5, E1) e RING (P14 pino 3, E2); referência no SLEEVE/GND (pino 6) |
| Subtração | L − R | TIP − RING (IN2L − IN2R), saturada em PCM16 |
| Polarização | nenhuma; referência no GND | nenhuma; acoplamento AC da placa |
| Passa-banda e notch do sEMG | sim | sim, mesma configuração, estado próprio |
| Ganho | digital 1..1000× | PGA 0..29 dB (padrão 20) e digital -20..+31 dB (padrão 0), iguais nos dois lados |
| Gate RMS | sim | sim, mesma configuração; o limiar não é ajustável em separado |
| Canal no pacote | sEMG | microfone (2000 Hz ECO, 4000 Hz Precision; 8 bits no boot, usar 12) |

No ECO o filtro do codec passa de 100-600 Hz para 0-940 Hz (só anti-alias) e os notches
do microfone (60/120/180 Hz) são ignorados. O gate por botão (B4) continua existindo e
deve ficar desligado na comparação. `n` restaura o microfone.

Com eletrodos no corpo, use o notebook só na bateria e sem outros equipamentos ligados à
rede conectados a ele ou à DK. A pinagem do P14 vem de `docs/analog-microphone.md` e deve
ser conferida na placa; a impedância de entrada do LINE IN e o corte do acoplamento não
foram verificados para eletrodos.
