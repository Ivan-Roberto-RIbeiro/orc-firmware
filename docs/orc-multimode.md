# ORC — ECO e Precision no mesmo firmware

Implementação no firmware, sem mudanças ou testes na workstation nesta entrega.
O firmware inicia em ECO e retorna a ECO ao desconectar. A seleção não é salva
em flash. O controlador `ipc_radio` é compartilhado pelos dois perfis.

## Configuração no Sysbuild

- `Kconfig.sysbuild` declara `ORC_MULTIMODE`, habilitado por padrão.
- `sysbuild.conf` contém `SB_CONFIG_ORC_MULTIMODE=y`.
- `sysbuild.cmake` repassa a escolha para `CONFIG_ORC_MULTIMODE` da imagem
  `${DEFAULT_IMAGE}` usando `set_config_bool` do SDK instalado.
- `Kconfig` inclui `src/modules/Kconfig.orc_profile`, que declara a opção da aplicação.
- `src/modules/orc_profile.c` mantém os descritores imutáveis dos perfis.

Na configuração Sysbuild do build, habilite `ORC: enable ECO and Precision`.
Para gerar ECO somente, altere `SB_CONFIG_ORC_MULTIMODE=n` (ou passe
`-DSB_CONFIG_ORC_MULTIMODE=n` nas opções CMake). Nesse caso, Precision é recusado
no controle BLE e a máscara de capacidades contém somente ECO.
Não é necessário criar outra imagem de aplicação nem alterar `ipc_radio` para
trocar o perfil. Use uma configuração de build limpa ao incorporar os novos
arquivos; a compilação/gravação deve ser feita pelo desenvolvedor.

Build sem Sysbuild: configure `CONFIG_ORC_MULTIMODE=y` na aplicação para incluir
os dois perfis. Seu padrão fora do Sysbuild é `n`. Se usar `SB_CONF_FILE` alternativo,
inclua a opção nele ou use o valor padrão `y` de `Kconfig.sysbuild`.

## Perfis e aquisição

| ID | Perfil | Mic | Filtro mic | sEMG por canal | Bloco | Notify/s | Payload máximo | MTU mínimo |
|---:|---|---|---|---|---|---:|---:|---:|
| 0 | ECO | 2 kHz / PCM8 | Banda 200–940 Hz | 1,5 kHz / PCM12 | 20 ms | 50 | 162 bytes | 165 |
| 1 | Precision | 4 kHz / PCM8 | Passa-baixa 1,5 kHz | 2,5 kHz / PCM16 | 10 ms | 100 | 172 bytes | 175 |

Os cortes são os coeficientes FIR existentes, definidos em -3 dB. I2S permanece
em 48 kHz: ambos usam o FIR de decimação por 12; somente ECO usa o segundo FIR
de decimação por 2. Cada bloco contém 40 amostras de mic e 30 pares sEMG em ECO
ou 25 pares em Precision. Mic é convertido de PCM16 interno para PCM8 com
arredondamento/saturação. ECO empacota sEMG em PCM12; Precision mantém PCM16.

A geração de captura inclui o perfil no bit 0 e muda a cada START/STOP/troca.
A solicitação de reinício é atômica e não espera hardware no callback BLE.
Somente a ISR do I2S altera os filtros, em um limite de buffer DMA: limpa seus
históricos, bloco parcial e fila; preenche o histórico antes de liberar amostras.
O primeiro bloco novo leva aproximadamente 108 ms em ECO ou 18 ms em Precision.
Cada bloco I2S carrega sua geração. O Sensor Hub rejeita blocos de gerações
antigas, inclusive os que já estavam sendo lidos quando chegou um comando.

O controle serializa START/STOP/seleção. STOP e seleção esvaziam as filas de
telemetria e sEMG; o sender verifica a geração antes de cada tentativa de envio.
Notificações já aceitas pelo Bluetooth não podem ser retiradas do rádio. O
receptor deve drenar a sessão antiga ao parar e respeitar versão/sessão do cabeçalho.
Há uma pausa de aquisição na transição, explicitada por uma nova sessão.

BMI270 continua real, com polling independente de 50 Hz. Em Precision, dois
pacotes consecutivos podem conter a mesma leitura: `IMU_NEW` distingue atualização
de repetição, e `imu_age_ms` informa a idade. Isso não converte a IMU para 100 Hz.

Os dois canais sEMG agora usam captura SAADC física por padrão (`CONFIG_ORC_SEMG_SIMULATION=n`
em `prj.conf`, módulo `src/modules/semg_adc.c`): **sEMG 1 em `P0.04` (`AIN1`, conector `A0`)** e
**sEMG 2 em `P0.07` (`AIN5`, conector `A3`, com `&pwm0`, `pwmleds` e `&board_id` desabilitados)**,
mantendo `zephyr,gain = "ADC_GAIN_1_6"` (escala interna `0–3,6 V` com `ADC_REF_INTERNAL = 0,6 V`;
na Audio DK `PCA10121` com `VDD = 1,8 V`, respeitar o limite elétrico nos pinos de `0 V` a `VDD + 0,3 V = 2,1 V`), resolução de
12 bits e `zephyr,oversampling = <0>`. A cadência usa `timer0` de 32 bits a 16 MHz (`1500 Hz` exatos
em ECO via `[10667, 10667, 10666]` ticks; `2500 Hz` exatos em Precision via `6400` ticks), disparada
na primeira amostra pós-warmup do microfone e com micro-ajuste de `±1` tick por bloco (mantendo a
conclusão do bloco sEMG entre `0,25` e `2,0` ms à frente do bloco de áudio) para acompanhar
o clock `HFCLKAUDIO` sem deriva. Cada leitura de 12 bits (`0..4095`) é convertida sem perda para
PCM16 interno por `(raw - 2048) * 16` (`-32768..+32752` em Precision; `-2048..+2047` após `/ 16` em
ECO). Para testes de bancada sem eletrodos, a simulação sintética permanece disponível reabilitando
`CONFIG_ORC_SEMG_SIMULATION=y` (modos 1, 2 ou 3). O formato PCM16 do transporte em Precision não
aumenta a resolução analógica nativa de 12 bits do SAADC.

## Controle BLE

Serviço: `12345678-1234-5678-1234-56789abcdef0`.
Telemetria Notify: `12345678-1234-5678-1234-56789abcdef1`.
Controle Read/Write: `12345678-1234-5678-1234-56789abcdef2`.
Os UUIDs e os handles anteriores são mantidos; controle ganhou a propriedade Read.

| Escrita (hex) | Ação |
|---|---|
| `01` | START no perfil selecionado; requer Notify habilitado e MTU suficiente |
| `02` | STOP; invalida a sessão e descarta filas pendentes |
| `03 00` | Seleciona ECO enquanto parado |
| `03 01` | Seleciona Precision enquanto parado e compilado com multimodo |

Use **Write Request / com resposta** para confirmar seleção e START.
Fluxo: STOP (`02`) → aguardar resposta → selecionar (`03 01`) → ler controle
e verificar perfil → habilitar Notify, se necessário → START (`01`).
Seleção durante streaming retorna ATT `0x03` (escrita não permitida). ID inválido
ou Precision ausente retorna `0x13` (valor não permitido). Comprimento inválido
retorna `0x0D`; offset inválido, `0x07`. START sem MTU suficiente retorna `0x13`.
Uma confirmação de seleção indica a configuração aceita; a ISR aplica o pedido
no próximo buffer e START libera apenas blocos da nova geração após aquecer os FIRs.

A leitura de controle tem 20 bytes, inteiros multibyte little-endian:

| Offset | Tamanho | Conteúdo |
|---:|---:|---|
| 0 | 1 | Versão desta resposta: 1 |
| 1 | 1 | Capacidades: bit0 ECO, bit1 Precision |
| 2 | 1 | Perfil selecionado: 0 ECO, 1 Precision |
| 3 | 1 | Streaming: 0 parado, 1 iniciado |
| 4 | 1 | Versão da telemetria: 4 ou 5 |
| 5 | 1 | Duração do bloco em ms: 20 ou 10 |
| 6 | 2 | Taxa do mic: 2000 ou 4000 Hz |
| 8 | 2 | Taxa por canal sEMG: 1500 ou 2500 Hz |
| 10 | 1 | Bits do mic: 8 |
| 11 | 1 | Bits do sEMG: 12 ou 16 |
| 12 | 1 | Amostras mic por bloco: 40 |
| 13 | 1 | Pares sEMG por bloco: 30 ou 25 |
| 14 | 2 | Taxa IMU: 50 Hz |
| 16 | 2 | Payload máximo: 162 ou 172 bytes |
| 18 | 2 | Sessão: 16 bits inferiores da geração interna |

## Telemetria e compatibilidade

O cabeçalho permanece com 32 bytes. Leituras 3-eixos ativam **bit7 (`0x80`, `SENSOR_FLAG_IMU_YAW`)**
e usam o layout little-endian `<2sBBIIIHHHHbBhhH` (offsets 24..29: `pitch int8`, `imu_age_ms uint8`
com sentinela `255` quando indisponível, `roll int16`, `yaw int16`; sessão em 30..31). Pacotes
legados sem `bit7` mantêm `<2sBBIIIHHHHhhHH`, continuando aceitos pelo decoder da workstation.
ECO preserva **v4**, mic bruto de 40 bytes (162 bytes máx.) e sEMG bruto
de 90 bytes.
Precision usa **v5**, com **bit6 ligado**. Mic bruto tem
40 bytes e sEMG bruto tem 100 bytes (quando presente, 172 bytes máx.). Após descompressão, cada
par Precision contém `CH1 int16 LE, CH2 int16 LE`, sem redução para 12 bits.
Os índices sEMG avançam por 25 em Precision e por 30 em ECO.

LZ4 continua independente por bloco (bit4 mic, bit5 sEMG), sem dicionário entre
pacotes. Se não diminuir, envia bruto. Os tamanhos brutos/enviados continuam nos
mesmos offsets 16/18 e 20/22. A IMU ocupa os mesmos 6 bytes em 24..29 e a sessão permanece em 30..31.
Rejeite combinação incompatível de versão/perfil/tamanhos, antes de alocar ou
reproduzir dados. Não tente interpretar v5 como ECO de 2 kHz/PCM12.

A workstation ainda precisa de seletor, decoder v5, escalas/taxas variáveis e
reprodução/gravação a 4 kHz para usar Precision. Ela não foi alterada nesta etapa.

## Conferência manual após build/gravação

Não foram executados build, flash, testes de hardware nem testes da workstation.
Foram feitas revisão de fontes, conferência das APIs no SDK instalado, limites
estáticos de payload e verificação de whitespace.

1. Boot: `Perfis ORC: ECO + PRECISION; inicial=ECO`.
2. Controle Read: capacidades `03`, perfil `00`; iniciar ECO e conferir ~250
   pacotes por 5 s, payload máximo 162 e recepção sem perdas na workstation v4.
3. Parar, selecionar `03 01`, ler perfil `01`, confirmar mic 4000/sEMG 2500,
   versão 5, 10 ms e payload máximo 172; iniciar com um receptor v5.
4. Conferir ~500 pacotes por 5 s, sem crescimento contínuo do slab. IMU continua
   ~250 leituras válidas por 5 s. Conferir Lost/Invalid no receptor.
5. Selecionar perfil durante streaming deve falhar; STOP → `03 00` → START
   deve voltar a ECO. Desconectar/reconectar também deve restaurar ECO.
6. Build `SB_CONFIG_ORC_MULTIMODE=n`: capacidades `01`, Precision recusado,
   ECO funcionando. Executar também com simulação desabilitada para o futuro ADC.

Precision pode exigir até 17.200 bytes/s de payload, sem contar overhead BLE;
ECO exige até 8.100. O ganho do LZ4 não é garantido para ruído/sinais reais.
MTU 247 comporta ambos, mas não garante vazão. O PC pode recusar PHY 2M/DLE.
O slab permanece em 100 blocos: 2 s ECO ou 1 s Precision. Capacidade maior de
fila não resolve um enlace sustentadamente mais lento que a aquisição.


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
