# Configuração de banda do microfone e gate pela workstation

Atualização: 20/10/2026. Implementado em fontes; build/flash/validação nas placas
são tarefas do desenvolvedor. Não foram executados testes da workstation.

## Uso

Conecte em Devices e abra **ORC → Configuração → Filtro do microfone e gate**.
Pare o stream para editar/aplicar:

| Campo | Opções |
|---|---|
| Corte inferior | 0 (desligado), 100, 150, 200, 250, 300 Hz |
| Corte superior ECO | 500, 700, 940 Hz |
| Corte superior Precision | 500, 700, 940, 1200, 1500 Hz |
| Gate | 1–100% do pico absoluto de uma calibração B4 de 500 ms |

**Aplicar no DK** envia a configuração e exige leitura correspondente antes de
exibir confirmação. **Ler do DK** recupera os valores atuais. Os campos editados
não alteram processamento até Apply. Sem suporte/erro, a interface mostra
configuração indisponível e mantém a recepção existente utilizável quando o
transporte continua conectado. Ler é permitido durante streaming; aplicar não.
Não há controles para alterar os três notches de 60/120/180 Hz nesta entrega.

Padrões de boot preservados: ECO 200–940 Hz; Precision 0–1500 Hz (passa-baixa);
gate 85%. A banda é guardada separadamente por perfil, em RAM. A porcentagem
é global ao DK. Desconectar retorna ao perfil ECO, preservando ajustes RAM;
reiniciar restaura padrões. Nada é salvo em flash nem aplicado automaticamente
a outro aparelho. As opções são discretas e numericamente verificadas; não é
um editor livre de coeficientes.

Mudar a banda cria nova geração de captura, limpa estados/filas antigas e
desliga/invalida a calibração do gate. Posicione o mic, espere estabilizar,
pressione B4 novamente e depois Play. Somente alterar a porcentagem preserva
o pico calibrado e recalcula `round(pico * porcentagem / 100)`; não liga um gate
desligado. Aplicação durante calibração é recusada. B5/zero IMU é preservado.
Limite de saturação permanece no pico original, não no limiar reduzido.

Quando a banda confirmada muda, a workstation limpa gráficos/estatísticas da
captura anterior para não rotular amostras antigas com a nova banda, preservando
gravação WAV retida. Listen, WAV e gráficos recebem o áudio já filtrado do DK.

## DSP e concorrência

30 pares de cortes: 18 válidos em ECO, 30 em Precision. Tabelas FIR Q30 de
321 taps a 4 kHz, Kaiser beta=7,86, produzidas offline por
`docs/design_bandpass_presets.py`, com NumPy 2.5.2/SciPy 1.18.1.
O cabeçalho gerado é `src/modules/board_audio_bandpass_presets.h`.
Não há geração de filtros, ponto flutuante nem alocação nova na ISR.
O runtime só escolhe uma tabela imutável; o ISR aplica na fronteira DMA.

Os coeficientes ECO padrão são os anteriores, byte a byte. Precision padrão
0–1500 mantém bypass da etapa adicional. Quando high=1500 e low>0, a etapa
adicional é passa-alta; o FIR 48k→4k existente continua responsável por 1500 Hz.
Para os demais cortes, a nova tabela substitui a etapa ECO ou ativa a etapa
de banda em Precision. Os três notches permanecem a 4 kHz.

O limite anterior de cinco estágios é respeitado: FIR de decimação + três
notches + até um FIR selecionável. Não há mais um filtro em cascata no ECO.
ECO mantém decimação 4k→2k; mesmo com corte inferior desligado, o FIR superior
anti-alias é obrigatório e high não ultrapassa 940 Hz.

Precision personalizado usa a etapa de 321 taps a 4 kHz e acrescenta **40 ms
de atraso de grupo** frente ao Precision padrão. ECO já tinha esses 40 ms.
O aquecimento descarta históricos antes de liberar blocos: aproximadamente
98 ms até o primeiro bloco Precision personalizado, contra 18 ms padrão;
ECO cerca de 108 ms. Transitórios dos notches continuam conforme mic-noise-filters.md.
Em Precision personalizado há aproximadamente 1,284 milhão de produtos
adicionais/s; duração da ISR e margem BLE precisam ser medidas na placa.
Tabelas novas ocupam 35.952 bytes de coeficientes em flash, além dos descritores;
o tamanho final do binário ainda depende do build.

Sensor Hub serializa Apply, START e B4. Publicação de tabela/geração usa
spinlock curto; estado de FIR é exclusivo da ISR. A verificação de geração
do bloco e sua entrada no gate usam o mutex de controle, impedindo uma amostra
do filtro antigo de contaminar a calibração iniciada após Apply.

## Contrato BLE opcional

Nova característica adicionada ao final do serviço:
`12345678-1234-5678-1234-56789abcdef4`, Read/Write com resposta.
UUIDs existentes e formatos de telemetria v4/v5, controle de 20 bytes e
features de 8 bytes permanecem.

Write v1: 8 bytes, `<BBHHBB>`:

| Offset | Tipo | Campo |
|---:|---|---|
| 0 | u8 | versão 1 |
| 1 | u8 | perfil esperado, 0 ECO / 1 Precision |
| 2 | u16 LE | corte inferior Hz |
| 4 | u16 LE | corte superior Hz |
| 6 | u8 | gate 1–100% |
| 7 | u8 | reservado, deve ser zero |

Read v1: 12 bytes, `<BBBBHHHH>`:
versão, perfil, porcentagem, flags reservados=0, low u16, high u16,
revisão u16, sessão/geração u16.

Escrita inválida: ATT 0x13; stream/calibração ativos: ATT 0x03;
tamanho inválido: 0x0D; offset: 0x07. Confirmar por readback.
Readback confirma a seleção aceita; a ISR aplica antes de liberar amostras
da geração nova. A revisão é de 16 bits, volátil, com wrap.

## Gateway v3

HELLO passa a `ORC-GW` + byte 03. O enquadramento OGW1/CRC não muda.
Workstation atual aceita gateway v1/v2/v3; somente v3 encaminha configurações.
Gateways antigos continuam com áudio/features conforme a versão, mas novos
controles ficam indisponíveis, sem enviar comandos desconhecidos.
Atualizar workstation ao atualizar gateway (clientes antigos podem recusar v3).

| Comando | Payload pedido | Resposta |
|---|---|---|
| 07 | vazio | 87: status int16 + Read v1 de 12 bytes |
| 08 | Write v1 de 8 bytes | 88: status int16 + Read v1 de 12 bytes após escrita |

UUID ...def4 é descoberto opcionalmente; Audio DK antigo retorna -ENOTSUP (-134).
Recusa ATT de configuração mantém a conexão para corrigir a entrada.
Timeout/erro de transporte continua exigindo desconexão para não reutilizar
armazenamento de callbacks ainda pendentes. Sem alteração nos pacotes de amostras.

## Bibliotecas e verificações

Runtime mantém Zephyr/nrfx/codec/LZ4 e PySide6/Bleak/lz4 da workstation.
Sem dependência de SciPy no DK ou no caminho de configuração da UI.
Qt widgets → OrcController asyncio → adapter BLE/USB; nenhuma I/O na thread GUI.
Domínio `OrcSettings` e codec validam perfil, tabela e faixa 1–100.

Gerador verificou resposta Q30 de todos os pares: bordas da cadeia FIR próximas
de -3 dB (erro <0,02 dB); rejeição FIR ECO de pelo menos 60 dB acima de 1 kHz;
limites dos coeficientes e acumulador. Notches acrescentam sua própria resposta,
logo esses valores não são uma medição acústica nem uma promessa da cadeia
incluindo o microfone. Resultados em `docs/bandpass_preset_metrics.json`.
Verificações de código: AST sem importar a aplicação, revisão de tamanhos/
limites/fluxo, formatação C e whitespace. **Sem build, flash, testes da
workstation, acesso BLE/USB ou testes de hardware.**

Conferência manual pendente após gravação: ler padrões; ajustar parado por BLE
e USB; confirmar RTT/readback, rejeição durante stream/B4, recalibração, troca
de perfil/reconexão/reset, WAV e latência/vazão no Precision personalizado.
Não considerar a UI ou o firmware validado no hardware por esta inspeção.
