# Microfone PDM (P1.09/P1.01) e sEMG no LINE IN

Ativo com `CONFIG_ORC_LINE_IN_SEMG=y` (`prj.conf`). Com `n`: microfone analógico no LINE TIP
([analog-microphone.md](analog-microphone.md)) e sEMG no SAADC (A0/A3). Não compilado,
gravado nem testado em hardware. Peça assumida: PUI DMM-3526-B-R (o usuário informou
"DMM 3256 BR").

## Por que o microfone não fica no P15 (PDM2)

P15 e LINE IN chegam ao mesmo IN2 do CS47L63, e `IN2_MODE` escolhe analógico **ou** PDM
(DS1249F2, Tabela 4-3; PCA10121 1.0.0, folha 4). O usuário pediu microfone externo e sEMG no
jack, então o PDM0 do nRF5340 lê o microfone e o codec fica só com o LINE IN.
A0 não serve (botão PLAY/PAUSE para GND) e A3 aciona um LED.

## Ligação (desligar a DK antes)

| Microfone | Audio DK |
|---|---|
| 4 VDD | P1 pino 1 (1,8 V). P1 pino 5 é 5 V: não usar |
| 3 CLK | P1.09 (D0), P3 pino 1 |
| 1 Output | P1.01 (D4), P3 pino 5 |
| 5 GND e 2 L/R | GND, P4 pino 7 |

100 nF entre VDD e GND junto ao microfone; fios curtos. Nada no P15.

| sEMG | Jack J7 | P14 |
|---|---|---|
| E1 (+) | TIP | pino 5 |
| E2 (−) | RING | pino 4 (corrige o "pino 3" de 02/12, que é a saída de fone) |
| referência | SLEEVE (GND) | pino 6 |

Com eletrodos no corpo: notebook só na bateria, sem outro equipamento ligado à rede no
computador ou na DK. O circuito não tem isolação.

Pinos trocados em 2026-12-03: P1.13/P1.12 (inacessíveis na bancada), depois P1.09/P1.14 e agora
P1.09/P1.01 (sem sinal no P1.14 na bancada; causa não confirmada). O P1.01 também vai ao gate do
transistor Q7A do LED3, com 1 MΩ para GND (PCA10121 1.0.0, folha 7): o LD3 pode acender com o
dado, e o firmware não deve acionar `led3_green`. P1.09 também é o TX da VCOM1; o
`app.overlay` o retira do `gpio_fwd`, e a segunda porta COM do J-Link pode receber lixo (usar a VCOM0).

## Parâmetros

| Item | Valor |
|---|---|
| Clock PDM | 12,288 MHz (ACLK) / 8 = 1,536 MHz; PCM 24 kHz (razão 64) |
| Borda | L/R em GND: subida; L/R em VDD: `CONFIG_ORC_PDM_MIC_LR_VDD=y` (descida) |
| Ganho do microfone | digital do PDM0, −20..+20 dB, 0 no boot; VOL−/VOL+ em 1 dB |
| Filtro do microfone | o mesmo FIR, um coeficiente a cada dois a 24 kHz; depois notches, FIR ECO e gate iguais |
| PGA do LINE IN | +25 dB em IN2L e IN2R (0x4068 e 0x4088 = 0x008000B2), 0..29 dB pela workstation |
| Escala | 0,5 Vrms a 0 dB: ±39,8 mV por fio com +25 dB; cerca de 823 PCM16/mV |
| Subtração | TIP − RING em 48 kHz, 17 bits, sem saturar; FIR para 4 kHz com 8 bits fracionários |
| Taxa do sEMG | Butterworth 8ª ordem em 0,4 × taxa e interpolação cúbica para 250..2500 Hz |
| Ganho digital do sEMG | 1× no boot (era 32× no SAADC), 1..1000× |
| Passa-banda, notch e gate do sEMG | iguais |
| Espera do pacote pelo bloco sEMG | 10 ms (4 ms no SAADC) |

A subtração é digital: o PGA amplifica cada fio antes do ADC. A rede comum aos dois fios
também é amplificada; se um fio passar de ±39,8 mV, reduzir o PGA. Microfone e sEMG usam o
mesmo relógio de áudio, sem deriva entre eles; os atrasos dos filtros são diferentes.

## Limitações

- O LINE IN tem cerca de 9,5 kΩ (10,5 kΩ do codec em paralelo com 100 kΩ da placa).
  Eletrodo passivo direto tende a perder sinal e rejeição de 60 Hz; o esperado é um
  amplificador antes do jack (`docs/semg-front-end.md` da workstation). Acoplamento de
  1 µF: corte de cerca de 15 Hz (calculado).
- A especificação da Nordic para PDM_CLK acima de 1,333 MHz não pôde ser lida (HTTP 403). O
  driver do SDK v3.3.0 aceita a divisão e o exemplo `dmic` permite até 3,5 MHz com ACLK.
- A opção de microfone no P15 (`CONFIG_ORC_PDM_MIC`, do mesmo dia) foi removida; era
  incompatível com o LINE IN e não tinha sido compilada.

## Conferir no RTT

```text
Microfone PDM: CLK P1.09 1,536 MHz, DATA P1.01, L/R em GND; ganho digital 0 dB (VOL+/VOL-)
I2S 48000 Hz; FLL1 lock; LINE IN / IN2L - IN2R: PGA +25 dB, digital 0 dB; reg 0x4068=0x008000b2
sEMG no LINE IN pronto: TIP - RING (IN2L - IN2R), 4000 Hz reamostrado, ganho digital 1x
```

Recalibrar o gate do microfone (B4). Fontes: datasheet DMM-3526-B-R rev. B, CS47L63 DS1249F2
(Tabelas 3-3, 3-4, 4-3) e PCA10121 1.0.0 (folhas 3, 4, 7 e 8).
