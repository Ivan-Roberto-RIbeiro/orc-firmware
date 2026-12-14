# AMM-3738-B-R no LINE TIP

**Inativo desde 2026-12-03** (`CONFIG_ORC_LINE_IN_SEMG=y`): microfone PDM em P1.09/P1.01,
[pdm-microphone.md](pdm-microphone.md). Este guia vale com a opção em `n`.

A captura usa o microfone MEMS analogico externo, em ambos os perfis ECO e
Precision. O microfone PDM interno nao e selecionado nesta configuracao.

Ligacao na nRF5340 Audio DK PCA10121 1.0.0:

- OUT do microfone: P14 pino 5, LINE TIP / LINE LEFT, ligado a IN2LP por
  capacitor de acoplamento na placa.
- GND: P14 pino 6, LINE GND, com terra comum da alimentacao.
- VDD: 1,8 V (P1 pino 1). Desacoplar junto ao microfone com 100 nF.
- LINE RING nao e usado. MICBIAS nao alimenta este microfone nesta ligacao.

## Configuracao do codec

Em `src/drivers/cs47l63_reg_conf.h`, `LINE_MIC_ANALOG_GAIN_DB` define o ganho
analogico inicial em +20 dB. O intervalo permitido e de 0 a 29 dB, em passos
de 1 dB. O valor inicial precisa ser validado com o sinal real: reduza o ganho
se houver saturacao. Nao ha ajuste automatico de ganho.

| Registrador | Valor | Funcao |
| --- | --- | --- |
| INPUT2_CONTROL1 (0x4060) | 0x00050000 | IN2 analogico, OSR de alto desempenho |
| IN2L_CONTROL1 (0x4064) | 0x10000000 | Entrada single-ended IN2LP |
| IN2L_CONTROL2 (0x4068) | 0x008000A8 | PGA +20 dB, digital 0 dB, sem mute |
| INPUT_CONTROL3 (0x4014) | 0x20000000 | Aplicar volumes |
| INPUT_CONTROL (0x4000) | 0x00000008 | Habilitar somente IN2L |
| ASP1TX1_INPUT1 / ASP1TX2_INPUT1 | 0x00800012 | IN2L nos dois slots I2S |

O codigo PGA e `0x40 + ganho_em_dB`, colocado nos bits 7:1. O volume
digital e `0x80` nos bits 23:16. -10 dBV e uma referencia de nivel de sinal,
nao o ganho de reset deste PGA (0 dB).

Referencia: [CS47L63 DS1249F2, secao 4.2](https://statics.cirrus.com/pubs/proDatasheet/CS47L63_DS1249F2.pdf).

`board_audio.c` aplica esta tabela e confere por leitura os registradores
de modo, fonte, ganho e roteamento, alem do status de IN2L. O RTT informa:

```text
Inicializando AMM-3738-B-R: LINE TIP / IN2L via CS47L63 + I2S
I2S 48000 Hz; FLL1 lock; LINE TIP / IN2L: PGA +20 dB, digital 0 dB; reg 0x4068=0x008000a8
```

Os filtros e taxas de ECO/Precision, o gate e o transporte BLE/LZ4 continuam
no mesmo pipeline. Recalibre o gate pelo botao 4 depois de posicionar o
microfone. Se alterar o ganho e regravar, calibre novamente.

Esta alteracao foi revisada estaticamente; compilacao, gravacao e validacao
eletrica/acustica devem ser feitas pelo desenvolvedor, conforme AGENTS.md.


## Rejeição de ruído de baixa frequência — 20/10/2026

Acrescentados três notches 60/120/180 Hz (largura individual 6 Hz), comuns aos
perfis e anteriores ao gate. Não alterado o ganho PGA +24 dB. Gate agora usa
85% do pico filtrado de 500 ms. Ver [mic-noise-filters.md](mic-noise-filters.md).

## Ganho analógico aumentado — 21/10/2026

`LINE_MIC_ANALOG_GAIN_DB` passou de 24 para 29 dB, em ECO e Precision.
A tabela 4-3 do DS1249F2 especifica 0x40–0x5D para 0–29 dB;
0x5E–0x7F são reservados. IN2L_CONTROL2 passa de 0x008000B0 para 0x008000BA.
O readback e o log existentes em board_audio.c acompanham a mesma macro.

O incremento de 5 dB corresponde a aproximadamente 1,778 vezes a amplitude
antes de saturação. Ele também amplifica o ruído presente na entrada, portanto
não garante maior diferença relativa entre repouso e deglutição. Comparar com
a mesma escala do gráfico e, inicialmente, gate desligado permite observar
sinais fracos que o gate poderia suprimir. Recalibrar B4 após regravar e
posicionar o mic; se houver recorte ou distorção, reduzir o ganho e recompilar.

Sem alteração em filtros, ganho digital (0 dB), gate, LZ4, taxas ou protocolos.
Nenhuma biblioteca/driver adicionada: permanece o CS47L63 do SDK local
C:/ncs/v3.3.0. Nenhuma atualização de executável da workstation/gateway exigida
por este ajuste. Resumos dos dois projetos atualizados. Verificação apenas
estática dos campos/arquivos; sem build, flash, testes da workstation ou físicos.


## Ganho analógico reduzido — 05/11/2026

A pedido do usuário, `LINE_MIC_ANALOG_GAIN_DB` passou de 29 para 10 dB, em ECO
e Precision. Código PGA 0x5D → 0x4A; IN2L_CONTROL2 (0x4068): 0x008000BA →
0x00800094. Ganho digital continua 0 dB (0x80), sem mute. A redução de 19 dB
corresponde a cerca de 1/8,9 da amplitude anterior, com mais margem antes de
saturação e sinal menor nos gráficos/WAV. O readback e o log de board_audio.c
seguem a mesma macro. Após regravar, conferir no RTT `PGA +10 dB` e
`reg 0x4068=0x00800094` e recalibrar o gate pelo botão 4.

Sem alteração em filtros, gate, LZ4, taxas, protocolos ou `ADC_GAIN_1_6` do
sEMG. Verificação apenas estática; sem build, flash ou testes.

## Ganho analógico ajustado para +20 dB — 05/11/2026

A pedido do usuário, `LINE_MIC_ANALOG_GAIN_DB` passou de 10 para 20 dB (ECO e
Precision), substituindo o ajuste de +10 dB do mesmo dia, que não chegou a ser
validado em placa. Código PGA 0x4A → 0x54; IN2L_CONTROL2 (0x4068):
0x00800094 → 0x008000A8. Em relação ao +29 dB original: -9 dB, ≈ 0,35× a
amplitude. Ganho digital 0 dB (0x80), sem mute. Após regravar, conferir no RTT
`PGA +20 dB` e `reg 0x4068=0x008000a8` e recalibrar o gate pelo botão 4.
Sem outras alterações; verificação apenas estática, sem build/flash/testes.

## Modo Diferencial Estéreo (L - R) e Filtro Passa-Faixa 100–600 Hz — 05/11/2026

Para aplicações como eletrodos de biopotencial/áudio ou rejeição diferencial de modo comum:
1. **Hardware / Codec**:
   - `IN2L` (TIP / pino 5 do conector P14) e `IN2R` (RING / pino 3 do P14) ativados simultaneamente com ganho casado PGA +20 dB (`LINE_MIC_CONTROL2` = `0x008000A8`).
   - Roteamento I2S: `ASP1TX1` = `0x800012` (IN2L, canal esquerdo) e `ASP1TX2` = `0x800013` (IN2R, canal direito).
   - SLEEVE (pino 6 do P14) conectado ao terra / referência (GND).
2. **Processamento Digital**:
   - Na rotina DMA I2S (`board_audio.c`), as amostras estéreo de 16 bits são desempacotadas e é calculada a diferença: $V_{diff} = V_{L} - V_{R}$ com saturação `INT16_MIN..INT16_MAX`.
   - Propriedade LTI: $\text{Filtro}(L) - \text{Filtro}(R) = \text{Filtro}(L - R)$, eliminando ruídos em modo comum antes do processamento com economia de 50% de CPU e memória.
3. **Filtro Passa-Faixa 100–600 Hz**:
   - Implementado filtro FIR de 321 coeficientes Q30 (janela Kaiser, atenuação > 50 dB) com corte exato em 100 Hz e 600 Hz (-3 dB na amostragem interna de 4000 Hz).
   - Definido como filtro padrão do modo ECO (`MIC_BANDPASS_DEFAULT_ECO = 30`).
   - Workstation atualizada (`ORC_UPPER_CUTS_HZ` com 600 Hz) para validação e seleção na interface gráfica.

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
| Polarização | interna 0,9 V | nenhuma; acoplamento AC da placa |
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

Nota: a seção de 05/11 sobre modo diferencial L − R não correspondia ao código encontrado em
02/12 (somente IN2L, duplicado nos dois slots).
