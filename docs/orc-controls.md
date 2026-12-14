## Gate e zero da IMU pelos botões do Audio DK

1. Conecte o DK na workstation e deixe o stream parado. Isso também seleciona
   Precision quando a recepção é pelo gateway USB.
2. Posicione o microfone na garganta e mantenha silêncio. Pressione **botão 4**.
   O DK mede o **máximo absoluto do áudio filtrado PCM16 por 500 ms** e usa
   **a porcentagem configurada (85% no boot)** desse pico, arredondada, como limiar. A workstation mostra amarelo durante a calibração
   e verde quando o gate está ligado. Start fica bloqueado durante a medição.
3. Outro toque em B4 **desliga o gate ou cancela a calibração**. Para recalibrar,
   deixe o stream parado e pressione novamente depois de desligá-lo.
4. Na posição desejada do pescoço, pressione **botão 5**. A orientação atual
   vira a referência 3D de **pitch/roll/yaw**. Outro toque redefine a referência, inclusive
   durante streaming. O indicador **Zero IMU: definido** fica verde quando há
   uma leitura recente; sem leitura válida, fica amarelo. B5 não alterna ligado/
   desligado: reiniciar o DK remove a referência.

O gate usa pico por bloco, abertura de aproximadamente 5 ms, sustentação de
100 ms e fechamento de aproximadamente 50 ms. Isso evita tratar cada passagem
da onda pelo zero como silêncio. Ele silencia trechos abaixo do limiar; não
remove ruído sobreposto à fala enquanto está aberto. Se a referência saturar
ou a captura falhar, a calibração não é ativada e o indicador pede repetir B4.
Um pico alto durante a calibração pode também bloquear fala fraca.

O processamento ocorre no firmware **antes de PCM8/LZ4**, afetando igualmente
gráfico, Listen e WAV. Não há dependência do PC para executar o gate ou o zero.
Os estados são voláteis: reiniciar apaga ambos. Trocar ECO/Precision apaga o
gate, pois muda o filtro; o zero da IMU permanece. A orientação usa fusão
Mahony de 6 eixos (acelerômetro 50 Hz + giroscópio 100 Hz/1000 dps OSR2):
pitch e roll são estabilizados pela gravidade, enquanto yaw é integrado do
giroscópio como ângulo relativo (sem magnetômetro, compensado por estimativa
estacionária de offset ZRO, mas ainda sujeito a deriva residual lenta; B5 zera
pitch, roll e yaw em 3D sem gimbal lock).

Os indicadores são confirmados pela característica opcional `...def3`, de
8 bytes, lida a 4 Hz enquanto parado e 1 Hz durante streaming. Cinza com
“sem confirmação/estado indisponível” **não significa desligado**: pode indicar
desconexão, estado antigo ou firmware sem suporte. Confirmações expiram após
3 segundos. Os pacotes de amostras, suas taxas e LZ4 permanecem v4/v5.
Pelo USB, atualize também `C:/Orc-gateway` (HELLO v2, comando 06). Gateway v1
continua recebendo sinais, mas não fornece o estado dos botões.

Os GPIOs do Audio DK são VOL- (`sw0`/P0.02), VOL+ (`sw1`/P0.03), B4 (`sw3`/P0.06) e B5 (`sw4`/P0.05), com debounce de
40 ms e um evento por pressão. Os dois canais sEMG físicos foram mapeados em
**P0.04 (`AIN0`, conector `A0`)** e **P0.07 (`AIN3`, conector `A3`, com `&pwm0`
desabilitado)** para não conflitar com B4/B5; nunca conecte sinais analógicos em
P0.02, P0.03, P0.05 ou P0.06 enquanto os botões estiverem ativos (VOL- diminui PGA 1 dB, VOL+ aumenta PGA 1 dB).


### Implementação

- `src/modules/orc_controls.c`: GPIO/debounce, janela de calibração, gate PCM16,
  referência de gravidade e snapshot de estado protegido por mutex.
- `src/modules/semg_adc.c`: captura SAADC real de 2 canais (`P0.04`/`AIN0` e
  `P0.07`/`AIN3`, 12 bits, `ADC_GAIN_1_6` preservado = escala interna `0–3,6 V`; na Audio DK `PCA10121` com `VDD = 1,8 V`, limite elétrico nos pinos `0..2,1 V`), cadenciada por
  `timer0` a 16 MHz (`1500 Hz` ECO / `2500 Hz` Precision) em fase com o áudio.
- `sensor_hub.c`: drena captura mesmo parado; serializa START/calibração/perfil,
  aplica gate antes da quantização e transmite IMU relativa.
- `main.c`: consulta os botões a cada 10 ms, sem trabalho em ISR.
- `ble_telemetry.c`: característica read-only `...def3`, sem alterar amostras.

Não foram executados build, flash ou testes de hardware; validação estática apenas.


### Rejeição de 60/120/180 Hz e limiar 85% — 20/10/2026

O firmware agora aplica três notches de largura individual 6 Hz na etapa
comum de 4 kHz, antes do gate. Os FIRs de ECO/Precision permanecem.
Efeito adicional calculado acima de 300 Hz: menos de 0,009 dB em magnitude.
Gate 500 ms agora usa 85% do pico original; a verificação de saturação continua
usando o pico original. Recalibrar B4 após gravar, com captura estabilizada.
Não houve alteração de protocolo ou testes da workstation/hardware.
Detalhes, transitórios e métricas: `C:/orc-firmware/docs/mic-noise-filters.md`.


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


## Correção da inicialização dos botões (`ORC_HAS_BUTTONS`) — 07/11/2026

Em `src/modules/orc_controls.c`, a guarda `#if defined(BTN_COUNT) && (BTN_COUNT > 0)` avaliava sempre como falsa no pré-processador porque `BTN_COUNT` é um valor de `enum orc_button_id` e não uma macro, fazendo `orc_controls_init()` retornar `-ENOTSUP` (`-134`) no boot e desabilitando a leitura de `sw0` (VOL-, `P0.02`), `sw1` (VOL+, `P0.03`), `sw3` (B4 / Gate, `P0.06`) e `sw4` (B5 / Zero IMU, `P0.05`). Foi definida a macro de pré-processador `ORC_HAS_BUTTONS` a partir de `DT_NODE_HAS_PROP(DT_ALIAS(sw0|sw1|sw3|sw4), gpios)` e substituídas as três ocorrências por `#if ORC_HAS_BUTTONS`, mantendo `enum orc_button_id`, `buttons[BTN_COUNT]`, debounce de `40 ms` e o polling de `10 ms` em `main.c`.
