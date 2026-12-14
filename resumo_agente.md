# resumo_agente — Firmware ORC Tiresias — contexto para agentes

Última atualização: **07/11/2026**, horário de referência America/Sao_Paulo.
Leia primeiro este arquivo e `AGENTS.md`. Resumo irmão: `C:\tiresias-workstation-main\resumo_agente.md`.

## 1. Objetivo e escopo

O projeto ORC Tiresias captura áudio, dois sinais sEMG e orientação do pescoço,
transporta os dados por BLE e os apresenta na Tiresias Workstation. O hardware
final desejado é uma placa customizada Tiresias; a implementação ORC atual é
validada no nRF5340 Audio DK. O gateway nRF5340 DK é uma segunda placa, opcional,
para contornar as limitações do Bluetooth integrado do notebook no modo Precision.

O usuário é Ivan. A workstation existente também possui funções Tiresias de
prescrições, audiogramas, fitting e DSP; a integração ORC deve preservar essas
funções e seguir sua organização, sem reescrever o produto inteiro.

Este documento é um ponto de retomada, não prova de firmware gravado nem de
teste físico. Valores abaixo foram confrontados com fontes/configurações locais
em 20/10/2026 e com os relatos do usuário. Diferencie sempre:
implementado em código, compilado, gravado, observado em log e validado ponta a ponta.

## 2. Regra obrigatória para qualquer IA ou agente

Por solicitação expressa do usuário, **toda intervenção de IA neste projeto deve
ser documentada no próprio projeto antes da entrega**:

1. Ler `AGENTS.md` e `resumo_agente.md` antes de trabalhar.
2. Registrar data, objetivo, arquivos alterados e comportamento resultante.
3. Para cada parâmetro alterado, informar nome/local, valor anterior, valor novo,
   unidade, motivo e efeitos sobre compatibilidade, qualidade, memória, latência
   e vazão, quando aplicável. Se o valor anterior não for conhecido, declarar isso.
4. Identificar bibliotecas, drivers, ferramentas e versões/faixas realmente
   utilizadas. Distinguir dependência declarada de versão instalada; não inventar
   versões. Explicar adição, remoção, substituição e mudança de responsabilidade.
5. Documentar mudanças de pinos, ganho, filtros, taxas, resolução, formatos,
   UUIDs, flags, buffers, prioridades, timeouts, perfis, UI e persistência.
6. Registrar as verificações executadas e seus resultados. Declarar separadamente
   o que NÃO foi testado, o que depende do usuário e eventuais falhas/bloqueios.
   Não chamar inspeção estática de teste físico ou de validação ponta a ponta.
7. Atualizar as seções afetadas deste resumo e os guias técnicos pertinentes em
   `docs/`. Acrescentar entrada ao histórico ao final; preservar o histórico.
8. Se houver impacto entre firmware, workstation e gateway, atualizar os
   documentos dos projetos afetados quando houver acesso autorizado; se não,
   registrar precisamente a sincronização pendente. Não deixar contratos divergentes.
9. Para uma investigação sem alteração funcional, registrar achado, evidência e
   próximo passo, sem apresentar hipótese como causa confirmada.

Esta obrigação não autoriza builds, flash, testes físicos, envio externo ou outras
ações vedadas pelas instruções do usuário. Respeitar `AGENTS.md`, preservar
alterações existentes e nunca reverter trabalho alheio para “limpar” o projeto.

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

## 17. Histórico de manutenção deste resumo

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
  - C:\ORC-workstation\src\tiresias_workstation\presentation\orc_screen.py (linhas 28–395): show_page() expandido para status, imu, semg, mic, ecord, graphs e configuration, exibindo apenas os cartões da subpágina ativa e adicionando config_status_panel (OrcStatusPanel) na página CONFIG → Status.
  - C:\ORC-workstation\src\tiresias_workstation\presentation\orc_sensor_config_panel.py (linhas 37–230): adicionado set_focus_sensor(sensor) ("imu", "semg", "mic" ou None) para exibir individualmente o grupo do sensor correspondente em cada subpágina de CONFIG, com aviso explicativo quando o slider está em MODO ECO ou MODO PRECISION.
  - C:\ORC-workstation\src\tiresias_workstation\presentation\theme.py (linhas 114–166): estilização QSS da barra lateral (#sidebarSectionLabel, #sidebar QPushButton) e do slider em formato pílula (#modeSlider::groove:horizontal 26 px, order-radius: 13px; #modeSlider::handle:horizontal circular branco 22 px).
  - C:\ORC-workstation\docs\orc.md (linhas 318–334): documentado o novo layout da ORC Workstation e o slider de modos.
  - C:\ORC-workstation\resumo_agente.md, C:\orc-test-mode\resumo_agente.md, C:\orc-firmware\resumo_agente.md e C:\tiresias-workstation-main\resumo_agente.md: registro sincronizado desta intervenção.
- Verificações feitas:
  - Compilação sintática (py_compile) sem erros de todos os módulos Python alterados em C:\ORC-workstation.
  - Conferência de preservação de CRLF (\r\n) em todos os arquivos editados e nos 4 esumo_agente.md.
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
- Preservação de quebras de linha CRLF (\r\n) nos arquivos Python editados, em docs\orc.md e nos 4 arquivos esumo_agente.md.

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
- Preservação de quebras de linha CRLF (\r\n) nos arquivos editados e nos 4 arquivos esumo_agente.md.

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
- Preservação de quebras de linha CRLF (\r\n) nos arquivos .bat, .py, docs\orc.md e nos 4 arquivos esumo_agente.md.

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

---

## Intervenção em 2026-11-30 — Investigação: DK exige reset após ser religado, botão encoberto pelo shield

### Objetivo
Verificar se o problema pode ser resolvido por software. Agente: Claude Code (Claude Sonnet 5.5). Investigação sem alteração funcional.

### Achados (inspeção estática)
- `src/modules/sensor_hub.c`: se `board_audio_init()` falha, `sensor_hub_init()` retorna sem iniciar sEMG, IMU nem a thread do Sensor Hub; `src/main.c` segue sem nova tentativa.
- `src/modules/board_audio.c`: `board_audio_init()` aceita uma única tentativa (`init_attempted`).
- BMI270: o driver Zephyr inicializa no boot (`POST_KERNEL`) e a aplicação não tenta novamente.
- `build/orc-firmware/zephyr/.config`: `CONFIG_REBOOT`, `CONFIG_RESET_ON_FATAL_ERROR` e `CONFIG_WATCHDOG` desabilitados.

### Hipóteses (nenhuma confirmada)
Falha de inicialização na partida a frio (codec CS47L63 ou BMI270) ou erro fatal sem reinício automático. Faltam o sintoma observado e o log RTT da partida com falha.

### Verificações realizadas
Leitura de fontes e configurações; `nrfutil list` e `nrfutil device reset --help` (`nrfutil device` 2.17.5).

### Não executado / pendências
Sem build, flash, reset ou teste físico. Comando de reset pelo PC proposto ao usuário (Audio DK, serial histórico `1050120317`, `--reset-kind RESET_PIN`), ainda não testado. Próximo passo: obter sintoma e log RTT antes de alterar o firmware. Nenhum impacto em workstation ou gateway.

### Complemento no mesmo dia — sintoma "conecta, sem dados"
- Relato do usuário: na falha, a placa conecta, mas não há dados.
- Inspeção: se `board_audio_init()` falha, `board_audio_reset_stream()` retorna `-EIO`, `sensor_hub_start()` falha e o START BLE é recusado com erro ATT `UNLIKELY`; no firmware BLE o produtor de dados nem é criado. Uma falha posterior do I2S também limpa `audio_ready`.
- `C:\orc-test-mode` (UART, `CONFIG_BT=n`) mantém IMU/SAADC para o DIAG quando o codec falha, mas o START também depende do áudio. Não confirmado qual firmware está gravado.
- Proposta, ainda não implementada: reinício por software (`CONFIG_REBOOT=y`, `sys_reboot`) quando o áudio não estiver pronto, com limite de tentativas. Equivalência com o botão de reset é inferência, sem teste.
- Para confirmar: ver se a workstation mostra erro no START ou "START accepted / waiting for valid packets" (neste caso a hipótese do codec não explica a falha), além do log RTT.
- Somente leitura de fontes (`orc-firmware`, `orc-test-mode`, `ORC-workstation`, NCS v3.3.0) e edição deste resumo. Sem build, flash ou teste. Registro em `C:\orc-test-mode\docs\ai-log.md` pendente.

### 2026-12-02 — correção dos pinos do sEMG (AIN0/AIN3)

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
  `sensor_hub.c`; `docs/orc-controls.md`, `docs/orc-multimode.md`, este resumo.
- Impacto: protocolo, vazão e latência inalterados. Mesma correção em
  `orc-test-mode`; rótulos e documentação em `ORC-workstation`; gateway sem mudança.
- Verificação: `git diff --check` e busca textual por `AIN`.
- Não executado: build, flash e teste físico. Os `zephyr.dts` em `build/` são
  anteriores à mudança. Pendente na bancada: recompilar, conferir entradas 0 e 3
  no `zephyr.dts` e verificar no painel os fios L (`A0`) e R (`A3`).
- Observado e não alterado: o canal 2 do sEMG segue sempre zero (o firmware envia
  L−R no canal 1); P0.04 também é o Botão 3 (`sw2`, não usado pelo firmware).
- Resultado do `git diff --check`: aponta só este arquivo, em CRLF na worktree
  (LF no HEAD, condição anterior a esta intervenção); os demais passam.
