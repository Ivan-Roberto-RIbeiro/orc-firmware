# Contexto técnico do firmware ORC (modo teste UART)

Referência técnica migrada de `resumo_agente.md` (seções 3 a 16) em 2026-11-27.
O estado atual e as pendências ficam em `context_prompt.md`; o histórico das
intervenções de IA fica em `docs/ai-log.md`. Valores abaixo foram conferidos
nas datas citadas; confira no código antes de usar.

## 3. Projetos, placas e ambiente

| Papel | Caminho / identificação |
|---|---|
| Transmissor de sensores | `C:\orc-firmware` |
| Placa transmissora | nRF5340 **Audio DK**, PCA10121; target `nrf5340_audio_dk/nrf5340/cpuapp` |
| Workstation atual | `C:\tiresias-workstation-main` |
| Gateway BLE central → USB | `C:\Orc-gateway` |
| Modo teste UART (clone do transmissor) | `C:\orc-test-mode` (`CONFIG_ORC_UART_LINK=y`; ver `docs/uart-test-mode.md`) |
| Placa gateway | nRF5340 **DK**, PCA10095; target `nrf5340dk/nrf5340/cpuapp` |
| Interface antiga, referência histórica | `C:\Teste bluetooth\interface.py` |
| SDK instalado | `C:\ncs\v3.3.0`; toolchain `C:\ncs\toolchains\936afb6332` |
| SDK nos logs | NCS `v3.3.0-ba167d9f3db4`; Zephyr `v4.3.99-fd9204a02d52` |
| Notebook | Acer Aspire 3 A315-53-33AD, Windows, Bluetooth integrado |

Seriais históricos: Audio DK `1050120317`; gateway `1050024137` (o VS Code pode
exibir zeros à esquerda). Confirmar fisicamente antes de gravar; não confiar
somente no nome da pasta selecionada no VS Code. Houve forte suspeita de firmware
do gateway gravado no Audio DK, por aparecer inicialização CDC em lugar do Sensor
Hub. O conteúdo atualmente gravado não foi lido/verificado pelo agente.

Ambos os builds Sysbuild incluem aplicação cpuapp e `ipc_radio` no cpunet.
Não confundir os dois targets nem gravar apenas uma imagem por suposição.
Os projetos têm arquivos herdados de outras aplicações Nordic/Tiresias;
existência de um arquivo não significa que esteja no caminho ativo do CMake.

## 4. Arquitetura e caminhos de dados

```text
AMM-3738-B-R → LINE TIP/IN2LP → CS47L63 → I2S 48 kHz → FIR/decimação
                                                         ↓
                                         gate PCM16 → mic PCM8
sEMG físico 2× (P0.04/AIN0/A0 + P0.07/AIN3/A3) → SAADC 12-bit (ADC_GAIN_1_6, 0–3,6 V) + TIMER0 16 MHz → PCM16 interno → PCM12 empacotado ECO ou PCM16 Precision
BMI270 real (6 eixos) → polling 50 Hz → Mahony 6 eixos → pitch/roll/yaw relativo (°) → zero 3D B5
                                                         ↓
                           Sensor Hub → LZ4/raw por bloco → Notify BLE
                              ├─ PC/Bleak → ECO → workstation
                              └─ gateway nRF5340 DK → USB CDC → Precision → workstation
```

O gateway não captura sensores e não descomprime/recomprime LZ4. A aplicação ORC
usa telemetria GATT; não confundir com transmissão Bluetooth LE Audio/LC3/BIS/CIS
dos exemplos Nordic herdados.

## 5. Especificações atuais

**Configuração nova (20/10):** a tabela abaixo apresenta padrões. Banda e gate
agora podem ser ajustados em ORC → Configuração, com confirmação do DK,
somente parado. Low 0/100/150/200/250/300 Hz; high ECO 500/700/940, Precision
também 1200/1500 Hz; gate 1–100%. Ajustes em RAM. UUID ...def4, gateway v3
via USB. Precision personalizado acrescenta 40 ms de atraso de grupo.
Contrato completo: `C:/orc-firmware/docs/audio-settings.md`.


| Parâmetro | ECO | Precision |
|---|---:|---:|
| ID do perfil / versão do pacote | 0 / v4 | 1 / v5 |
| Microfone mono | 2.000 amostras/s, PCM8 com sinal | 4.000 amostras/s, PCM8 com sinal |
| Filtro do microfone | Passa-banda 200–940 Hz, cortes -3 dB | Passa-baixa 1.500 Hz |
| sEMG | 2 × 1.500 amostras/s, 12 bits com sinal empacotados | 2 × 2.500 amostras/s, 16 bits com sinal |
| BMI270 | 50 Hz (6 eixos), pitch/roll/yaw relativo inteiros com sinal | Mesmo |
| Duração / notificações | 20 ms / 50 por segundo | 10 ms / 100 por segundo |
| Amostras mic / pares sEMG por pacote | 40 / 30 | 40 / 25 |
| Bytes mic / sEMG sem compressão | 40 / 90 | 40 / 100 |
| Cabeçalho / payload máximo | 32 / 162 bytes | 32 / 172 bytes |
| MTU ATT mínimo | 165 | 175 |
| Payload máximo por segundo | 8.100 bytes/s = 64,8 kbit/s | 17.200 bytes/s = 137,6 kbit/s |
| Recepção prevista na UI | Bluetooth direto | Gateway USB |

As taxas de payload não incluem overhead/retransmissões BLE ou enquadramento USB.
LZ4 não garante redução para ruído; dimensionar para raw. PCM8/PCM12 já são
reduções de resolução; LZ4 em si é sem perdas sobre esses bytes.
O transporte PCM16 de sEMG não garante ADC físico com 16 bits de resolução.

`SB_CONFIG_ORC_MULTIMODE=y` em `sysbuild.conf` habilita ambos no mesmo firmware,
repassado por `sysbuild.cmake` para `CONFIG_ORC_MULTIMODE`.
Boot e desconexão retornam a ECO; seleção não é persistida em flash.
Trocar perfil exige stream parado e inicia nova geração/sessão, invalida filas
antigas e aquece filtros. O perfil não exige outra imagem de rádio.

## 6. Microfone, codec e filtros

Desde 2026-12-03 (`CONFIG_ORC_LINE_IN_SEMG=y`): sEMG no LINE IN (PGA +25 dB) e microfone PDM em P1.09/P1.01, ver
[pdm-microphone.md](pdm-microphone.md). O texto abaixo vale com a opção em `n`.

Fonte atual: **MEMS analógico PUI Audio AMM-3738-B-R**, externo. Para a Audio DK
PCA10121 1.0.0, a ligação documentada é:

- OUT → P14 pino 5, **LINE TIP/LEFT** → IN2LP do CS47L63.
- GND → P14 pino 6, LINE GND, terra comum.
- VDD → 1,8 V, P1 pino 1; desacoplamento local de 100 nF.
- LINE RING não é usado. Não alimentar por MICBIAS nessa configuração.

LINE IN é entrada de áudio; HEADPHONE é saída. O mic externo continua usando
o **codec interno da placa**, não um codec I2S externo.
O PGA foi configurado em **+20 dB** (reduzido de +29 dB em 05/11/2026; ajuste intermediário de +10 dB substituído), ganho digital 0 dB, sem AGC.
`LINE_MIC_ANALOG_GAIN_DB` em `src/drivers/cs47l63_reg_conf.h` aceita 0–29 dB.
`IN2L_CONTROL2` (0x4068) = 0x008000A8 nessa configuração.
IN2 é analógico single-ended; IN2L é duplicado nos dois slots ASP1/I2S.
Reduzir ganho se houver saturação, documentar mudança e recalibrar gate.

`board_audio.c` inicializa codec/FLL/I2S e confere registradores e status.
A comparação dos mixers ASP ignora bits de status somente leitura:
0x00808012 lido versus 0x00800012 configurado não deve causar falso erro;
o bit de status é mascarado, preservando a verificação de fonte/volume.

I2S permanece 48 kHz, via nrfx. FIR 48k→4k e, em ECO, FIR Q30 de 321 taps
4k→2k. O segundo FIR tem atraso de grupo de 40 ms, aproximadamente 44 ms nos
dois estágios; isso não é a latência total do sistema. Os coeficientes ECO
atuais têm -3 dB em 200/940 Hz e rejeição numérica acima de 1 kHz de cerca de
84 dB ou melhor. `docs/design_eco_filter.py` e `docs/eco_filter_metrics.json`
registram o projeto NumPy/SciPy. Não confundir resposta numérica com teste acústico.
Três notches de 60/120/180 Hz, largura individual 6 Hz, são aplicados na
etapa comum de 4 kHz, antes do FIR ECO/gate. Efeito adicional de magnitude
acima de 300 Hz <0,009 dB (numérico). Total: 5 estágios em ECO/4 Precision.
Ver `C:/orc-firmware/docs/mic-noise-filters.md`, inclusive transitórios IIR.
Não há alinhamento físico de latência entre áudio e IMU garantido pelo timestamp.

Histórico: o VM3011 PDM soldado foi usado via CS47L63/I2S; investigou-se ZPL e
clock PDM de 3,072 MHz. A captura digital chegou a funcionar. A rota VM3011
não é a fonte selecionada atualmente. Comentários antigos ainda podem citá-la.

## 7. IMU e sEMG

BMI270 real (IMU de 6 eixos: acelerômetro + giroscópio, **sem magnetômetro**) em I2C1,
endereço **0x68** (retornado de 0x69 para 0x68 em 05/11/2026), SDA **P1.02**, SCL **P1.03**, INT1 **P1.14**. Barramento 100 kHz;
`zephyr,concat-buf-size=<257>` no overlay. `CONFIG_BMI270_TRIGGER_NONE=y`: polling de
50 Hz na thread `IMU_50Hz`, sem depender da IRQ. O `bmi270_sample_fetch` do driver
Zephyr lê os 12 bytes (`ax..gz`) em um único burst I2C; `sensor_hub_init` configura
acelerômetro a 50 Hz e giroscópio a 100 Hz / 1000 dps / OSR2 (~20,8 Hz de banda,
modo de baixo ruído `PERF_OPT` + `NOISE_PERF`), aguardando 50 ms no boot para o
startup de 45 ms do giroscópio.

`orc_controls.c` executa fusão Mahony 6 eixos em quaternion (`kp = 2,0 rad/s` sobre o
erro de gravidade quando `0,75·g ≤ |a| ≤ 1,25·g`) com calibração estacionária ZRO do
giroscópio (semente de 25 amostras / 500 ms + acompanhamento lento `EMA α = 0,005`
limitado a `±0,035 rad/s` ≈ `±2,0 °/s`, zona morta estacionária `0,005 rad/s`).
Pitch (`-90..+90°`) e roll (`-180..+180°`) são corrigidos pela gravidade; **yaw
(`-180..+180°`) é relativo**, integrado pelo giroscópio em torno da vertical
gravitacional (zerado no boot e em cada B5, ainda sujeito a deriva residual lenta sem
magnetômetro). Ausência/idade excessiva (>100 ms) aparece como indisponível, nunca
como zero “válido”. Precision pode repetir uma leitura em dois pacotes; `IMU_NEW` e
idade distinguem atualização de repetição.

Já ocorreu CHIP_ID=0x20 em vez de 0x24; posteriormente logs confirmaram sensor
pronto e aproximadamente 250 leituras válidas/5 s com ângulos variando.
Não desabilitar a checagem de ID para esconder uma nova falha.

sEMG agora usa **captura SAADC física de 2 canais** por padrão (`CONFIG_ORC_SEMG_SIMULATION=n`
em `prj.conf`, implementada em `src/modules/semg_adc.c/.h`):
- **sEMG 1 (`OUT`)** → **`P0.04` (`NRF_SAADC_AIN0`, conector `A0` da Audio DK)**, `channel@0`.
- **sEMG 2 (`OUT`)** → **`P0.07` (`NRF_SAADC_AIN3`, conector `A3` da Audio DK)**, `channel@1`.
- **GND comum** entre os módulos externos e `GND` da Audio DK (`PCA10121`). **Atenção elétrica crítica (`PCA10121`)**: diferentemente de DKs comuns em `3,3 V`, na **nRF5340 Audio DK** a linha `VDD` (`P1` pino 1, regulada pelo PMIC `nPM1100` `VOUTB`, limite de sobrecorrente `~150 mA`) e o barramento `I2C1` (`P1.02`/`P1.03`, compartilhado com os 4 sensores onboard `INA231`) operam em **`1,8 V`**. Portanto: alimentar o `BMI270` em `1,8 V` (`VDD`, nunca inverter `VCC`/`GND` nem injetar pull-ups de `3,3 V`/`5 V` em `P1.02`/`P1.03`), e nos pinos SAADC `P0.04`/`P0.07` nunca exceder **`VDD + 0,3 V = 2,1 V`** (mesmo com `ADC_GAIN_1_6` mantendo escala numérica interna `0–3,6 V`, tensões `> 2,1 V` conduzem pelos diodos ESD internos para a malha de `1,8 V`; se o módulo AFE sEMG operar em `3,3 V`/`5 V`, limitar a saída a `0..1,8 V` ou usar divisor/resistor série).
- **Ganho preservado**: `zephyr,gain = "ADC_GAIN_1_6"` mantido inalterado nos dois canais com `ADC_REF_INTERNAL` (`0,6 V` → fundo de escala `0–3,6 V`), resolução de `12` bits (`0..4095`, `~0,879 mV/LSB`), `ADC_ACQ_TIME_DEFAULT` (`10 µs`) e `zephyr,oversampling = <0>` (sobrescrevendo o `<8>` herdado do `.dtsi` base da placa, que bloquearia varredura multicanal com `-EINVAL`).
- **Isolamento de conflitos no overlay**: `P0.05` (Botão 5 / Zero IMU) e `P0.06` (Botão 4 / Calibrar Gate) foram removidos do `&adc`; `&pwm0` e `pwmleds` foram desabilitados para liberar `P0.07` (usado por padrão como `PWM_OUT0` do LED RGB1 no `.dtsi` da Audio DK); `&board_id` (`voltage-divider` em `&adc 0`) foi desabilitado para que `CONFIG_VOLTAGE_DIVIDER` não reconfigure o canal 0 no boot. P0.04 também é o Botão 3 da placa (`sw2`, não configurado por `orc_controls.c`): pressioná-lo aterra o fio L. Até 02/12/2026 o overlay usava `NRF_SAADC_AIN1`/`AIN5`, que no nRF5340 são P0.05 (Botão 5) e P0.26 (`A5`); binários gerados antes disso ainda amostram esses pinos.
- **Cadência e sincronismo**: `timer0` de 32 bits a `16 MHz` (`CONFIG_COUNTER=y`, alias `semg-timer`) dispara a thread `sEMG_SAADC` (prioridade preemptiva `5`) exatamente em `1.500 Hz` em ECO (`[10667, 10667, 10666]` ticks = `32.000` ticks / `2 ms`) ou `2.500 Hz` em Precision (`6.400` ticks = `400 µs`). O disparo inicia na primeira amostra pós-warmup do microfone (`board_audio.c` → `semg_adc_notify_audio_epoch`) e `semg_adc_on_block_consumed` aplica micro-ajuste de `±1` tick (`62,5 ns`) por bloco (`±8` máx.) para manter a entrega do bloco sEMG entre `0,25` e `2,0` ms à frente do bloco de áudio, acompanhando o clock `HFCLKAUDIO` sem deriva em sessões longas.
- **Escala**: cada código `raw` de 12 bits (`0..4095`) é convertido bijetivamente para PCM16 por `(CLAMP(raw, 0, 4095) - 2048) * 16` (`-32768..+32752` em Precision; `-2048..+2047` exatos após `/ 16` em ECO, centrando `1,80 V` em `0` e preservando todos os 12 bits). A simulação sintética continua disponível se reabilitada (`CONFIG_ORC_SEMG_SIMULATION=y`, modos 1/2/3). Filtro anti-alias analógico depende do módulo AFE externo.

## 8. Botões, gate e zero da IMU

- **B4**, `sw3`, P0.06: parado, mede pico absoluto do áudio filtrado PCM16 por
  500 ms e usa **a porcentagem configurada (padrão 85%)** do máximo como threshold. Outro toque desliga/cancela;
  para recalibrar, desligar e iniciar nova calibração parado.
- Gate antes da quantização/LZ4: ataque ~5 ms, sustentação 100 ms, fechamento
  ~50 ms. Silencia abaixo do limiar; não remove ruído sobreposto à fala aberta.
  Saturação/falha de captura invalida calibração. START é bloqueado durante ela.
- **B5**, `sw4`, P0.05: define a postura 3D atual como zero de pitch, roll e yaw
  por decomposição quaternion da gravidade e do rumo horizontal na referência
  escolhida (sem gimbal lock mesmo com montagem vertical a 90°). Outra pressão
  redefine; não alterna desativação. Não é subtração ingênua de ângulos de Euler.
- Debounce 40 ms, consulta no main a cada 10 ms.
- Reiniciar apaga gate e referência; trocar perfil apaga gate, preserva zero IMU.
- Conectar primeiro, escolher perfil, posicionar no pescoço, B4 em silêncio,
  B5 na postura desejada, depois Play. O gateway seleciona Precision ao conectar.

Workstation mostra LEDs/indicadores de calibração, gate e zero. Estado cinza
indisponível não significa “desligado”. Leitura opcional `...def3` a 4 Hz
parado/1 Hz em streaming, expira após 3 s.

## 9. BLE: localização e contrato

Implementação ativa: `C:\orc-firmware\src\bluetooth\ble_telemetry.c`.
Nome anunciado: `Tiresias_DK`. Uma conexão por vez.
UUIDs:

| Função | UUID |
|---|---|
| Serviço | 12345678-1234-5678-1234-56789abcdef0 |
| Telemetria Notify | 12345678-1234-5678-1234-56789abcdef1 |
| Controle Read/Write | 12345678-1234-5678-1234-56789abcdef2 |
| Estado gate/IMU Read | 12345678-1234-5678-1234-56789abcdef3 |

Controle com resposta: `01` START, `02` STOP, `03 00` ECO, `03 01` Precision.
START requer CCC habilitado e MTU suficiente. Seleção somente parado.
Resposta de controle: 20 bytes little-endian; versão, capacidades, perfil,
streaming, versão telemetria, duração, taxas mic/sEMG, bits, amostras por
bloco, taxa IMU, payload máximo e sessão. Layout completo em `docs/orc-multimode.md`.

Telemetria: cabeçalho fixo de 32 bytes, seguido de mic e sEMG. Com `bit7` (`0x80`,
`SENSOR_FLAG_IMU_YAW`) ligado, formato `<2sBBIIIHHHHbBhhH`; sem `bit7` (legado 2 eixos),
`<2sBBIIIHHHHhhHH`.

| Offset | Campo (`bit7 = 1`, atual 3 eixos) | Campo (`bit7 = 0`, legado 2 eixos) |
|---:|---|---|
| 0 | Magic `TS` (2 bytes) | Magic `TS` (2 bytes) |
| 2 / 3 | Versão u8 / flags u8 | Versão u8 / flags u8 |
| 4 / 8 / 12 | Sequência u32 / captured_ms u32 / primeiro índice sEMG u32 | Mesmo |
| 16 / 18 | Tamanho bruto mic u16 / tamanho bruto sEMG u16 | Mesmo |
| 20 / 22 | Tamanho enviado mic u16 / tamanho enviado sEMG u16 | Mesmo |
| 24 / 25 | Pitch i8 (`-90..+90`) / idade IMU ms u8 (`0..100`, ou `255` ausente) | Pitch i16 (`24..25`) |
| 26 / 28 | Roll i16 (`-180..+180`) / yaw i16 (`-180..+180`) | Roll i16 (`26..27`) / idade IMU ms u16 (`28..29`, `65535` ausente) |
| 30 | Sessão u16 | Sessão u16 |

Flags: bit0 mic, bit1 sEMG, bit2 IMU válida, bit3 IMU nova,
bit4 mic LZ4, bit5 sEMG LZ4, bit6 Precision, bit7 `SENSOR_FLAG_IMU_YAW` (IMU 3 eixos compacta).
Ausência IMU com `bit7=1` grava `pitch=0, roll=0, yaw=0, age=255` no fio e é normalizada
no decoder para `None` e `imu_age_ms=65535`. ECO: dois valores com sinal de 12 bits em
3 bytes. Precision: pares CH1/CH2 int16 little-endian. Gateway USB encaminha `bit7` em
passthrough binário sem alteração de firmware (`max_payload` continua 162 / 172 bytes).

LZ4 usa blocos independentes de mic e sEMG, sem dicionário entre pacotes;
somente envia comprimido se ficar menor. Decoder valida tamanhos antes de
descomprimir; não é arquivo/frame LZ4 genérico. Workstation atual aceita v4/v5,
recusa v3. Perdas são identificadas por sequência/sessão, não por IDs USB.

Features: 8 bytes `<BBHHH>`: versão 1, flags, limiar PCM16, duração calibrada ms,
revisão. Flags: gate ligado, calibrando, zero definido, IMU recente,
gate aberto, calibração falhou (bits0–5).

Slab Sensor Hub: 100 blocos (até 2 s ECO / 1 s Precision), prioridade 12.
Thread BLE: prioridade 11. Menor número tem maior prioridade preemptiva.
MTU alvo 247, PHY 2M/DLE 251 solicitados quando aplicável; negociação real
depende da central. Aumentar fila não resolve vazão sustentada insuficiente.

## 10. Workstation: produto e arquitetura

Página **Devices** existente centraliza conexão:
Tiresias Bluetooth (DSP), ORC Bluetooth (ECO), ORC USB gateway (Precision).
Selecionar receptor desconectado → buscar/listar → selecionar → Connect.
Não compartilhar clientes/handles BLE entre threads/protocolos.

Menu lateral **ORC**:
- **Configuração**: perfil, sensores, LEDs gate/zero, saída e ganho Listen,
  janela temporal e escalas.
- **Gráficos**: mic, dois sEMGs, um gráfico pitch/roll/yaw sobrepostos (azul/vermelho/verde);
  Play/Stop, RX/Lost/Invalid, bitrate, Listen, Gravar WAV e Salvar WAV.
Trocar página não encerra sessão/gravação. Preservar as telas DSP/Tiresias.

Camadas: presentation (Qt), application (coordenação), domain (sem Qt/Bleak),
adapters (protocolos/transporte). Operações BLE/USB fora da thread da GUI.
Gráficos Qt próprios; não introduzir matplotlib/sounddevice só porque existiam
na interface antiga.

Bitrate: bytes de pacotes ORC válidos aceitos no último segundo ×8, antes da
descompressão, incluindo cabeçalho; exclui overhead rádio/USB/retransmissões.
Não confundir aceitos no firmware com entregues ao aplicativo.
Gaps são NaN nos gráficos e silêncio no WAV (limitados a 5 s por salto).
IMU mantém indicação de validade/idade e não vira linha zero quando ausente.

WAV: microfone mono, PCM8 **sem sinal no arquivo**, 2 ou 4 kHz conforme captura.
Os bytes no BLE são PCM8 com sinal. Gravação retida mantém taxa original.
Falha de salvar deve preservar dados temporários; não depender de cwd gravável.

Listen: Qt Multimedia em processo auxiliar QProcess, para não congelar GUI com
driver de áudio. QAudioSink no auxiliar; enumeração/abertura/limpeza não bloqueiam
recepção. Conversão 2/4 kHz para formato aceito pelo dispositivo (48/44,1 kHz,
por exemplo), preservando fase/duração. Conversão atual por retenção de amostra,
não recupera frequências removidas. Ganho Listen 0,25–16×, inicial 1×, só na
escuta; não altera WAV/telemetria. Filas limitadas, áudio servido a cada 10 ms.
Abertura/enumeração com prazo 5 s; falta de progresso durante reprodução 2 s.
Mute/Stop/desconexão descartam áudio pendente. Mensagem FFmpeg de inicialização
não é erro; consultar `Audio error`. Normalização dos enums QAudio/QtAudio evita
falso erro NoError. Atraso dos buffers não deve crescer indefinidamente.

## 11. Gateway USB: implementação e situação

Gateway nRF5340 DK: BLE central → pacotes ORC originais → USB nativa **J3/nRF USB**.
J-Link serve para programar/RTT; suas VCOMs não são o transporte ORC.
No Windows, descrição pode ser ORC Precision Gateway ou USB Serial Device.
VID/PID configurado no protótipo: **2FE3:0004**. Não assumir que uma COM qualquer
ou dispositivo listado no VS Code seja CDC do gateway.

`src/main.c`: comandos PC; `src/orc_central.c`: scan ativo, conexão/GATT/Precision;
`src/usb_bridge.c`: CDC/CRC/filas; `app.overlay`: `orc_usb` em `zephyr_udc0`.
USB device stack NEXT, CDC ACM Zephyr, QtSerialPort na workstation.
Firmware não escreve logs no fluxo CDC binário; logs são RTT.

USB frame: `OGW1`, tipo u8, request u16, comprimento u16 (máx.256), payload,
CRC32 IEEE u32 de cabeçalho+payload. Inteiros little-endian.
Respostas: tipo|0x80, mesmo request, status int16 e dados. HELLO 01 responde
`ORC-GW` + byte 02 após status; cliente aceita v1/v2.
CONNECT 02 faz scan/descoberta/CCC/MTU/STOP/seleção Precision/leitura e validação.
03 START/STOP, 04 status, 05 desconectar, 06 features (v2).
90 entrega telemetria, 91 perda de conexão. Sem DTR, encerra BLE.
USB line coding de 1.000.000 baud não é a taxa física USB.
Fila TX de 128 frames, reserva 8 para controle. Não há reconexão/start automáticos.
Gateway escolhe primeiro anunciante do UUID ORC; usar um transmissor por vez.

Workstation lista todas as portas seriais retornadas pelo Qt, incluindo J-Link,
sem abri-las nem filtrar descrição/fabricante. “A confirmar” só vira “Gateway confirmado” após
handshake/conexão. Não inventar UUID BLE em porta serial.

**DIAGNÓSTICO RETOMADO PELO USUÁRIO EM 20/10/2026.**
A retomada não autoriza builds/flash/testes anteriormente vedados.
Estado anterior e evidências acumuladas (ver atualização no histórico):

- Já houve `Gateway error -116`. No SDK local, 116 = ETIMEDOUT. Houve resposta
  USB nessa tentativa; timeout pode ser scan BLE (12 s) ou etapa posterior
  (esperas de operação de 6 s). Sem log posterior ao Connect não foi localizada.
- Logs recentes do gateway (`1050024137`) mostram UDC/CDC e HCI/identidade,
  não mostram `PRECISION ready` nem captura ponta a ponta validada.
- Aviso ACL `8 != 10` é diferença entre buffers controlador/host, não causa
  comprovada do timeout. USB “configuration is not enabled or suspended” no
  boot também não comprova sozinho falha de enumeração.
- O usuário atribuiu ao Audio DK logs semelhantes ao gateway; foi orientado
  a regravar o projeto correto selecionando serial. Depois relatou ausência
  de erro, mas não forneceu log Sensor Hub/advertising suficiente para confirmar.
- Último sintoma: nenhuma porta USB na workstation. VS Code mostra J-Link
  `1050024137`, VCOM0 COM4 e VCOM1 COM3; isso não comprova CDC nativa.
- Última imagem do Gerenciador de Dispositivos mostra COM6, COM7, COM8 em
  “Outros dispositivos”; “Portas (COM e LPT)” estava recolhida. Não foi
  confirmado qual item corresponde ao gateway nem o status/driver de cada um.
- Próximo passo pendente, somente quando usuário retomar: identificar o item
  que muda ao reconectar J3; obter Propriedades→Geral (código/status) e
  Detalhes→IDs de Hardware, procurar VID_2FE3&PID_0004; distinguir problema
  Windows/CDC de listagem Qt. Não instalar driver aleatório por suposição.
- OB/EXT laranja/amarelo no Audio DK indica seleção de codec externo ou pinos
  flutuantes durante reset. Espera-se seleção interna para CS47L63 mesmo com
  mic analógico externo. Não é diagnóstico autossuficiente de firmware travado.

## 12. Histórico de decisões e evidências

1. Senóide de 600 Hz gerada no firmware validou BLE/recepção antiga.
2. Tentativa SAADC para mic foi abandonada: mic interno é PDM via codec;
   LINE IN/HEADPHONE não são entrada direta SAADC.
3. Slab/prioridades melhoraram envio de mic. Ao incluir sEMGs Precision, PC
   integrado ficou em PHY1M/DLE27; ~300 pacotes/5 s versus 500 necessários,
   slab100/100 e descartes. Sem falhas de API não significa sem perda de dados.
4. ECO reduziu carga. Usuário mostrou ~250 pacotes/5 s, slab0, falhas/retries0,
   mic+sEMG+IMU, LZ4/raw variável e informou Lost=0 naquela sessão.
   Isso não garante toda condição futura nem valida gateway Precision.
5. BMI270 passou de CHIP_ID inesperado para 50 Hz real com ângulos variando.
6. Interface ORC integrada seguindo Qt/arquitetura existente; gráfico IMU único.
7. Listen teve falhas/GUI travada/NoError indevido; adotados auxiliar de processo,
   formatos negociados, resampling com continuidade e filas limitadas. Houve
   relatos de voz fina/atrasada/picotada e uma falha transitória com Lost;
   usuário posteriormente informou melhora. Não declarar qualidade final medida.
8. Multimodo Sysbuild e gateway Precision implementados; gateway foi recriado
   em `C:\Orc-gateway` após usuário apagar pasta anterior `C:\Gateway`.
9. Gate B4 e zero B5 adicionados com estado na workstation.
10. Migração para AMM analógico, PGA24dB, máscara de leitura ASP corrigida;
    passa-alta ECO elevado de 100 para 200 Hz. Usuário relatou funcionamento
    antes da reorganização da UI.
11. Reorganização Devices + ORC Configuração/Gráficos e bitrate concluída em
    código. Diagnóstico USB/placa/driver permanece pendente conforme seção 11.

## 13. Restrições, validação e documentação antiga

O usuário pediu **não executar testes da workstation**. Não iniciar aplicação,
áudio, scans/conexões ou testes automatizados sem mudança explícita dessa instrução.
Os AGENTS dos firmwares reservam build, flash e testes físicos ao desenvolvedor.
Nesta entrega de resumo foram feitas leitura de fontes e verificação documental,
sem build/flash/testes. Não modificar código ou dependências por “limpeza”.

Ao retomar, ler fontes atuais, estado Git quando existente e configurações de
build; arquivo em disco não prova que a placa foi regravada. Não apagar build,
logs ou arquivos do usuário. Confirmar serial/target antes de orientar gravação.

Alguns guias têm trechos históricos desatualizados:
- `docs/semg-ble-test.md`: ainda contém VM3011/100 Hz e frase de falta de decoder
  Precision, embora tabela/código atuais já tenham evoluído.
- `docs/orc-multimode.md`: parágrafo dizendo que workstation “ainda precisa”
  de v5 é histórico; decoder v5 já existe.
- README gateway ainda cita fluxo antigo checkbox/ORC Tiresias; usar Devices
  e seção ORC conforme `C:\tiresias-workstation-main\docs\orc.md`.
Este resumo explicita essas divergências; não reescreve retroativamente evidências
ou afirma que todas as etapas antigas foram testadas.

Pendências de produto: terminar enumeração/conexão USB e validar Precision;
validar em hardware a captura física dos dois sEMGs (`P0.04`/`A0` e `P0.07`/`A3`); qualidade/latência e saturação do mic na montagem;
testes sustentados de vazão/queda/reconexão quando autorizados; atualização dos
trechos históricos dos guias. Nenhuma pendência foi implicitamente autorizada
para execução pela criação deste resumo.

## 14. Referências e arquivos para aprofundar

- Firmware: `docs/analog-microphone.md`, `docs/orc-controls.md`,
  `docs/orc-multimode.md`, `docs/semg-ble-test.md` (ressalvas acima).
- Workstation: `docs/orc.md`, `docs/architecture.md`, `docs/ble-protocol.md`,
  `docs/product-requirements.md`, `pyproject.toml`.
- Gateway: `C:\Orc-gateway\README.md` e `AGENTS.md`.
- Datasheet CS47L63: https://statics.cirrus.com/pubs/proDatasheet/CS47L63_DS1249F2.pdf
- Datasheet AMM: https://puiaudio.com/file/specs-AMM-3738-B-R.pdf
- Esquemáticos locais: `C:\Users\Ivan\Downloads\nRF5340 Audio Development Kit - Hardware files 1_0_0`
  → subpasta `PCA10121-nRF5340 Audio Development Board 1_0_0`
  → `Schematic_Layout pdf files\PCA10121_Schematic_And_PCB.pdf`.

## 15. Modelo para registrar cada intervenção futura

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
Documentos/resumos sincronizados:
```

## 16. Mapa específico deste repositório: firmware

| Arquivo | Responsabilidade / parâmetros |
|---|---|
| `src/main.c` | Inicializa Sensor Hub, controles, BLE; polling dos botões |
| `src/modules/sensor_hub.c/.h` | Slab, sessão/geração, mic, IMU, sEMG, gate e fila de envio |
| `src/modules/board_audio.c` | CS47L63, nrfx I2S, DMA/ISR, FIR/decimação, reinício por geração |
| `src/modules/board_audio_eco_filter.h` | Coeficientes ECO gerados; não editar sem atualizar projeto/métricas |
| `src/drivers/cs47l63_reg_conf.h` | Tabelas codec, fonte LINE IN, PGA +20 dB |
| `src/drivers/cs47l63_comm.c` | Comunicação/inicialização codec |
| `src/modules/orc_profile.c/.h` | Descritores e capacidades ECO/Precision |
| `src/modules/Kconfig.orc_profile` | Opção CONFIG_ORC_MULTIMODE |
| `src/modules/Kconfig.semg_sim` | Habilitação/modos de sEMG simulado (opcional para bancada) |
| `src/modules/semg_adc.c/.h` | Captura SAADC real 2 canais (`P0.04`/`AIN0` + `P0.07`/`AIN3`), `ADC_GAIN_1_6` preservado, `timer0` 16 MHz |
| `src/modules/orc_controls.c/.h` | Botões, gate, fusão Mahony 6 eixos, calibração ZRO gyro e zero 3D IMU |
| `src/bluetooth/ble_telemetry.c/.h` | GATT, controle, compressão, envio, contadores RTT |
| `src/lib/lz4.c` | LZ4 C incorporado ao build; não há versão pip no firmware |
| `app.overlay` | BMI270/I2C, I2S, SAADC real (`P0.04`/`P0.07`), `timer0`, desabilitação de `pwm0`/`pwmleds`/`board_id` |
| `prj.conf` | Bluetooth, buffers, sensores, SAADC/Counter, RTT (`CONFIG_ORC_SEMG_SIMULATION=n`) |
| `Kconfig.sysbuild`, `sysbuild.conf`, `sysbuild.cmake` | Repasse de multimodo e composição Sysbuild |

Bibliotecas/infraestrutura: Zephyr RTOS (threads, slabs, filas, semáforos,
GPIO/I2C/Sensor API, GATT), Nordic nrfx I2S, controlador Bluetooth em ipc_radio,
driver Bosch BMI270 do Zephyr, código CS47L63, LZ4 C local.
NumPy/SciPy são ferramentas offline para projeto do FIR, não executam no MCU.
SEGGER J-Link/RTT é depuração, não canal de telemetria do produto.
Números de versões exatos de LZ4/driver devem ser obtidos dos respectivos fontes
se forem alterados; não foram deduzidos de pacotes Python.

RTT útil do transmissor: banner `Firmware Tiresias Sensor Hub`, fonte de mic,
FLL/I2S, IMU pronta, sEMG SIMULADO, `Advertising BLE iniciado`, perfil/START,
`BLE TX`, `BLE ... payload`, slab e descartes. Em 5 s espera-se cerca de
250 notificações ECO ou 500 Precision; primeira janela pode ser parcial.
Logs `aceitos` significam aceitação pelo stack, não confirmação da workstation.

Padrão de escrita: preservar estilo Zephyr e APIs públicas. Não bloquear callback
BLE/ISR com processamento de UI ou calibração longa. Reset de filtros pertence
ao contexto de aquisição, respeitando geração, não a um callback concorrente.
Se alterar taxas/formatos, atualizar simultaneamente descritores, limites,
encoder, decoder da workstation e validação do gateway.
