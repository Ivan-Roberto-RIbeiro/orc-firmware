# AMM-3738-B-R no LINE TIP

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
analogico inicial em +10 dB. O intervalo permitido e de 0 a 29 dB, em passos
de 1 dB. O valor inicial precisa ser validado com o sinal real: reduza o ganho
se houver saturacao. Nao ha ajuste automatico de ganho.

| Registrador | Valor | Funcao |
| --- | --- | --- |
| INPUT2_CONTROL1 (0x4060) | 0x00050000 | IN2 analogico, OSR de alto desempenho |
| IN2L_CONTROL1 (0x4064) | 0x10000000 | Entrada single-ended IN2LP |
| IN2L_CONTROL2 (0x4068) | 0x00800094 | PGA +10 dB, digital 0 dB, sem mute |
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
I2S 48000 Hz; FLL1 lock; LINE TIP / IN2L: PGA +10 dB, digital 0 dB; reg 0x4068=0x00800094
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
