# ORC ECO v4 — teste no nRF5340 Audio DK

Este documento descreve o perfil ECO v4, preservado no firmware multimodo.
O boot e uma nova conexão começam em ECO. A seleção Precision, feita com o
stream parado, está descrita em [orc-multimode.md](orc-multimode.md).
A workstation ECO atual continua compatível com v4; precisa de decoder e
controles próprios para Precision v5. A interface antiga/v3 não decodifica v4.

## Aquisição e carga

| Canal | Configuração |
|---|---|
| Microfone real (fonte configurada no codec) | 2000 amostras/s, PCM8 com sinal, banda 200–940 Hz |
| sEMG 1 e 2 | 1500 amostras/s por canal, PCM12 com sinal e empacotado |
| BMI270 externo real | Pitch/roll em graus inteiros com sinal, polling de 50 Hz |
| Pacote | 20 ms: 40 amostras de microfone + 30 pares sEMG + último IMU válido |

Os sEMGs continuam **simulados no DK** por `CONFIG_ORC_SEMG_SIMULATION=y`.
O microfone e o BMI270 são reais. Modos de teste sEMG em `prj.conf`:
`CONFIG_ORC_SEMG_SIMULATION_MODE=1` (senoides de 100/150 Hz), `2` (rajadas
alternadas de 2 s num período de 4 s) ou `3` (ruído de estresse).
A fonte interna fornece PCM16; o envio arredonda, divide por 16 e satura em
[-2048, 2047]. O futuro driver ADC deve fornecer 30 pares em 20 ms, na mesma
escala PCM16, incluindo contador, geração da aquisição e `sample_count=30`. Não há ADC físico
sEMG ativado nesta entrega. Uma futura fonte real precisa de filtro anti-alias
adequado antes de produzir amostras a 1500 Hz.

São 50 notificações/s e **no máximo 162 bytes por notificação**, ou 8100 bytes/s
de payload de aplicação. IMU e metadados já estão nesses bytes. Isso não inclui
cabeçalhos/fragmentação/retransmissões do rádio e não garante a vazão do PC.
O slab continua com 100 blocos, agora equivalentes a até 2 s de aquisição.

## Microfone e filtro

A rota física permanece VM3011 → CS47L63 → I2S a 48 kHz. O FIR existente
decima 48k→4k; um segundo FIR inteiro Q30, 321 taps, decima 4k→2k.
Os cortes solicitados são definidos em **-3 dB a 100 e 940 Hz**.
Na resposta numérica dos coeficientes Q30, a rejeição máxima na faixa de
1–2 kHz é inferior a -84 dB; na faixa 0–40 Hz, inferior a -81 dB.
O atraso de grupo do segundo FIR é 40 ms (aproximadamente 44 ms nos dois FIRs).
Esse atraso é do áudio; pitch/roll não recebe a mesma compensação temporal.
O timestamp do pacote representa a leitura no firmware, não alinhamento físico
calibrado entre sensores. Estado e cálculo dos FIRs pertencem à ISR do I2S;
não foi acrescentado ponto flutuante nessa ISR.
`design_eco_filter.py` reproduz os coeficientes com NumPy/SciPy. Essa validação
numérica não mede o tempo de execução da ISR no hardware.

## BMI270 e diagnóstico

Ligação confirmada: **SDA=P1.02, SCL=P1.03, INT1=P1.14, endereço 0x68**.
`app.overlay` declara uma única interrupção INT1. A captura usa polling de 50 Hz
(`CONFIG_BMI270_TRIGGER_NONE=y`), portanto não depende da interrupção.
O barramento i2c1 fica em 100 kHz, mantendo os outros dispositivos do DK.
O driver Zephyr inicializa o BMI270 e carrega a configuração do sensor.
O sensor deve estar alimentado e conectado antes do reset/boot do DK.

Pitch = atan2(-ax, sqrt(ay²+az²)); roll = atan2(ay, az), arredondados para graus
inteiros. São inclinações baseadas na gravidade, sem fusão com giroscópio;
acelerações durante movimento alteram essas estimativas. A orientação dos eixos
é a do módulo e não foi calibrada para a montagem mecânica.

RTT esperado: `BMI270 real: bus=... endereco=0x68`, seguido de
`IMU REAL Bosch BMI270 detectado e pronto.` e contagens de leituras de 50 Hz.
Se a inicialização falhar, a leitura de CHIP_ID registra retorno e valor esperado
`0x24`. Retorno negativo indica falha de acesso; ID correto com driver não pronto
direciona a investigação para os erros de inicialização/configuração do Zephyr.
Não se substituem leituras ausentes por zeros nem por dados simulados.
Na tela, pitch/roll ficam indisponíveis quando o último valor tem mais de 100 ms
(idade informada pelo DK mais tempo desde a recepção no PC).

## Protocolo BLE

Serviço `12345678-1234-5678-1234-56789abcdef0`; Notify termina em `...def1`;
Controle termina em `...def2`. START=`01`, STOP=`02`. MTU mínimo: 165.
O pedido de intervalo de 7,5 ms continua ativo; a central decide se o aceita.

Cabeçalho de 32 bytes, little-endian: `<2sBBIIIHHHHhhHH`.
Magic `TS`, versão **4**, flags, sequência, captured_ms, primeiro índice sEMG,
tamanhos brutos mic/sEMG (40/90), tamanhos enviados, pitch, roll, idade e sessão.
Flags: bit0 áudio, bit1 sEMG presente, bit2 IMU válido, bit3 nova leitura IMU,
bit4 mic LZ4, bit5 sEMG LZ4. Bits6–7 reservados. Sem IMU: idade=65535.
Há no máximo 40 bytes de mic e 90 bytes de sEMG após o cabeçalho.

O LZ4 é tentado independentemente em cada bloco. Só é enviado se resultar em
menos bytes que o bruto, com o respectivo bit ligado. Caso contrário, é enviado
o bloco bruto com bit desligado. A descompressão no PC é limitada a 40/90 bytes.
Não se infere compressão pelo conteúdo, e blocos não dependem dos anteriores.

Cada par sEMG usa 3 bytes, com A e B em complemento de dois de 12 bits:
`b0=A[7:0]`, `b1=B[3:0]<<4 | A[11:8]`, `b2=B[11:4]`.
Exemplo A=-2048 e B=2047: `00 F8 7F`. A tela usa escala PCM12 ±2048.
Perdas são indicadas por sequência/índice; não são ocultadas por compressão.

## Workstation e validação manual

A tela mostra ECO, três gráficos, pitch/roll e status do BMI270. WAV: mono,
PCM8 sem sinal a 2000 Hz. No BLE, PCM8 é com sinal. Listen respeita 2000 Hz.
Os buffers de gráficos continuam limitados a 5 s; playback, a 200 ms.

Após recompilar e gravar o DK manualmente, reinicie o workstation e clique
Start stream. Espere aproximadamente **250 pacotes por 5 s** (251 no primeiro
intervalo é normal), `max_pacote<=162`, `semg` próximo de `aceitos` e `imu`
próximo de `aceitos` quando o sensor está válido. `lz4_blocos` conta os blocos
efetivamente comprimidos; zero no teste de ruído pode ser normal.
O critério é ausência de crescimento sustentado da fila, descartes no DK e
Lost/Invalid no PC. `falhas=0` sozinho não prova ausência de perdas.
Teste prolongado com sEMG modo 3, microfone ativo e movimento do IMU é necessário
para confirmar o enlace. Não foram executados build, flash ou testes físicos
pelo agente, conforme AGENTS.md.
