# PDP 2027 — Firmware da Placa de Pré-carga e Descarga

Firmware da **PDP 2027** (STM32G473CET6), placa responsável por supervisionar a energização do sistema de alta tensão (HV) do veículo: verifica as condições iniciais, acompanha a pré-carga dos capacitores do inversor, valida o estado das contatoras (AIRs) e **abre o shutdown circuit** (`UC_FAULT`) em caso de falha.

> ⚠️ **Sistema de segurança.** Este código foi compilado e testado em simulação no PC, mas **ainda não foi validado em hardware**. Veja a seção [TODO](#todo) antes de usar no carro.

- Especificação: [`docs/especificacao_firmware_pdp_2027.md`](docs/especificacao_firmware_pdp_2027.md) (versão atual) e [`docs/PDP 2027.md`](docs/PDP%202027.md) (rascunho antigo)
- Protocolo CAN: [`docs/PDP_2027.dbc`](docs/PDP_2027.dbc)

---

## Sumário

- [Visão geral](#visão-geral)
- [Pinout](#pinout)
- [Máquina de estados](#máquina-de-estados)
- [Plausibilidade das contatoras](#plausibilidade-das-contatoras)
- [Comunicação CAN](#comunicação-can)
- [LEDs de status](#leds-de-status)
- [Arquitetura do código](#arquitetura-do-código)
- [Como compilar](#como-compilar)
- [Testes no PC](#testes-no-pc)
- [Debug](#debug)
- [Definições confirmadas com a equipe](#definições-confirmadas-com-a-equipe)
- [TODO](#todo)

---

## Visão geral

| Item | Valor |
| :--- | :--- |
| MCU | STM32G473CET6 (Cortex-M4F), HSI + PLL → **64 MHz** |
| Ferramentas | STM32CubeIDE 2.x / STM32CubeMX (`PDPACD.ioc`) ou CMake + Ninja + arm-none-eabi-gcc |
| CAN | FDCAN2 (PB12 RX / PB13 TX), **500 kbit/s**, quadros clássicos, ID de 11 bits |
| ADC | ADC1, 8 bits, IN1 = `DC_BUS_REF`, IN2 = `BAT_SENSING`, disparado pelo TIM6 a 2 kHz via DMA circular |
| Laço principal | 1 kHz (SysTick / `HAL_GetTick`) |
| Mensagens periódicas | 10 Hz (TIM7) |

### Temporização

| Fonte | Frequência | Uso |
| :--- | :--- | :--- |
| SysTick | 1 kHz | Base de tempo: entradas, máquina de estados, LEDs |
| TIM6 | 2 kHz | Gatilho (TRGO) do ADC1 |
| TIM7 | 10 Hz | Agenda as mensagens CAN periódicas |
| TIM2 / TIM3 | — | Configurados no `.ioc`, **não utilizados** (ver TODO) |

---

## Pinout

| Pino | Nome | Tipo | Lógica |
| :--- | :--- | :--- | :--- |
| PA0 | `DC_BUS_REF` | ADC1_IN1 | Tensão escalonada do inversor |
| PA1 | `BAT_SENSING` | ADC1_IN2 | Tensão escalonada da bateria HV |
| PA3 | `HV_ON` | Entrada | Alto = mais de 60 V no inversor |
| PA4 | `BUS_CHARGED` | Entrada | Alto = inversor ≥ 90% da bateria |
| PA5 | `IMD_LED` | Entrada | Alto = falha no IMD |
| PA6 | `BMS_LED` | Entrada | Alto = falha no BMS |
| PA7 | `UC_FAULT` | Saída push-pull (pull-down externo) | **Baixo = falha** (abre o shutdown circuit), alto = sem falha |
| PA8 / PA9 / PB15 | `STATUS_LED_2/1/3` | Saída | LEDs de status |
| PB0 | `AIR-AUX` | Entrada | **Baixo = AIR- fechada** |
| PB1 | `SAFETY_OK` | Entrada | Alto = shutdown circuit fechado |
| PB2 | `AIR+AUX` | Entrada | **Baixo = AIR+ fechada** |
| PB10 | `BUS_CHARGED_HIGH_LIMIT` | Entrada | Lógica positiva |
| PC13 | `BUS_CHARGED_LOW_LIMIT` | Entrada | Lógica positiva |
| PC14 | `DC_CONNECT` | Entrada | Alto = conector do inversor conectado |
| PB12 / PB13 | `FDCAN2_RX/TX` | CAN | — |

---

## Máquina de estados

```mermaid
stateDiagram-v2
    [*] --> SETUP
    SETUP --> SAFETY_OFF : verificações ok\n(BMS/IMD sem falha)
    SETUP --> SETUP : BMS/IMD em falha\n(aguarda, sem erro)
    SETUP --> ERROR : BAT_SENSING baixo / DC_CONNECT=0 /\nAIR fechada / SAFETY_OK=1 / ADC sem dados
    SAFETY_OFF --> PRECHARGE : SAFETY_OK=1
    SAFETY_OFF --> ERROR : HV_ON=1 por mais de 5 s\n(falha de descarga)
    PRECHARGE --> RUNNING : BUS_CHARGED=1
    PRECHARGE --> SAFETY_OFF : SAFETY_OK=0
    PRECHARGE --> ERROR : 5 s: DC_BUS_REF < 50% BAT\n10 s: sem BUS_CHARGED
    RUNNING --> SAFETY_OFF : SAFETY_OK=0 / BUS_CHARGED=0 /\nBMS / IMD
    ERROR --> [*] : reset do MCU\n(físico ou via CAN)
    note right of ERROR
        De qualquer estado:
        plausibilidade das AIRs
        ou shutdown via CAN
    end note
```

| Estado | Valor CAN | `UC_FAULT` | Descrição |
| :--- | :---: | :---: | :--- |
| `SETUP` | 0 | **falha** (baixo) | Mantém o shutdown aberto, espera `SETUP_SETTLE_MS` (100 ms) e faz as verificações iniciais |
| `SAFETY_OFF` | 1 | ok (alto) | Aguarda a master switch (`SAFETY_OK`) e vigia a descarga (`HV_ON`) |
| `PRECHARGE` | 2 | ok (alto) | Janela de 10 s; verificação de 50% em 5 s |
| `RUNNING` | 3 | ok (alto) | Veículo pronto |
| `ERROR` | 4 | **falha** (baixo) | Shutdown aberto. Travado até reset (físico ou via CAN) |

Sequência de energização: a placa liga com `UC_FAULT` em falha (pull-down externo) → `SETUP` verifica tudo com o shutdown aberto → `SAFETY_OFF` leva `UC_FAULT` para alto → o circuito de falta é **rearmado manualmente** no hardware → a master switch fecha o shutdown (`SAFETY_OK`) → `PRECHARGE` → `RUNNING`.

Regras gerais:

- Erros têm prioridade sobre transições normais no mesmo ciclo.
- Vários erros simultâneos são acumulados numa máscara de bits (`ErrorCode_t`) e o **primeiro erro** é guardado como causa raiz provável.
- `ERROR` é *latched*: só sai com reset do microcontrolador (físico ou pelo comando CAN `PDP_RESET_CMD`), voltando para `SETUP`.
- `UC_FAULT` é reescrito a cada ciclo de 1 ms a partir do estado. `Error_Handler()` e os handlers de exceção (HardFault etc.) também forçam a falha.

### Códigos de erro

| Código | Nome | Quando |
| :---: | :--- | :--- |
| 1 | `BAT_SENSING_LOW` | Setup: `BAT_SENSING ≤ BAT_SENSING_THRESHOLD` |
| 2 | `DC_CONNECT_OFF` | Setup: conector do inversor desconectado |
| 3 | `AIR_CLOSED_AT_SETUP` | Setup: AIR- ou AIR+ fechada com o shutdown aberto (contatora soldada) |
| 4 | `PLAUS_AIR_MINUS` | AIR- diverge do esperado por mais de `PLAUS_DELAY_MS` |
| 5 | `PLAUS_AIR_PLUS` | AIR+ diverge do esperado por mais de `PLAUS_DELAY_MS` |
| 6 | `PRECHARGE_SLOW` | Em 5 s, `DC_BUS_REF < 50% BAT_SENSING` |
| 7 | `PRECHARGE_TIMEOUT` | Em 10 s, `BUS_CHARGED` não subiu |
| 8 | `CAN_SHUTDOWN` | Recebido comando de shutdown via CAN |
| 9 | `ADC_NOT_READY` | Setup: ADC sem amostras |
| 10 | `INTERNAL` | Estado inválido (corrupção de memória) |
| 11 | `SAFETY_OK_AT_SETUP` | Setup: `SAFETY_OK` alto mesmo com o `UC_FAULT` em falha (caminho do `UC_FAULT` não abre o shutdown) |
| 12 | `DISCHARGE_TIMEOUT` | `SAFETY_OFF`: `HV_ON` continua alto `DISCHARGE_TIMEOUT_MS` (5 s) após a entrada no estado |

---

## Plausibilidade das contatoras

Os auxiliares das AIRs têm lógica invertida (0 = fechada); `Inputs.c` converte para `air_minus_closed` / `air_plus_closed`. A cada 1 ms:

| Contatora | Deve estar fechada quando |
| :--- | :--- |
| AIR- | `SAFETY_OK == 1` |
| AIR+ | `SAFETY_OK == 1 && BUS_CHARGED == 1` (a bobina da AIR+ é alimentada pelo shutdown) |

Uma divergência só vira **erro** se persistir por `PLAUS_DELAY_MS` (100 ms). Isso cobre o tempo mecânico de fechamento/abertura após mudanças em `SAFETY_OK` ou `BUS_CHARGED` e também filtra ruído. A plausibilidade continua sendo calculada em `ERROR` para a telemetria mostrar o estado real.

---

## Comunicação CAN

Todos os IDs ficam a partir de `CAN_ID_BASE = 0x010` (em `CAN.h`; mudar a base desloca todos). Quanto menor o ID, maior a prioridade: comandos, depois avisos, depois telemetria. Payloads em **little-endian (Intel)**. O DBC está em [`docs/PDP_2027.dbc`](docs/PDP_2027.dbc).

| ID | Nome | Dir. | DLC | Envio | Conteúdo |
| :--- | :--- | :---: | :---: | :--- | :--- |
| `0x010` | `PDP_SHUTDOWN_CMD` | RX | ≥1 | — | `[0] = 0xA5` → PDP vai para `ERROR` |
| `0x011` | `PDP_RESET_CMD` | RX | ≥1 | — | `[0] = 0x5A` → reinicia o MCU (aceito em `SETUP`, `SAFETY_OFF`, `ERROR` e HAL error; **ignorado** em `PRECHARGE`/`RUNNING`) |
| `0x012` | `PDP_HAL_ERROR` | TX | 6 | a cada 100 ms enquanto preso no `Error_Handler` | `[0..3]` endereço de quem chamou `Error_Handler()`, `[4]` estado na falha, `[5]` contador |
| `0x013` | `PDP_ERROR` | TX | 4 | 10 Hz + ao entrar em `ERROR` | `[0..1]` máscara de erros, `[2]` primeiro erro, `[3]` estado da falha (`0xFF` = nenhuma) |
| `0x014` | `PDP_STATE` | TX | 5 | 10 Hz + no boot + a cada transição | `[0]` estado, `[1]` anterior, `[2..3]` tempo no estado (×100 ms), `[4]` flags (b0 aguardando BMS/IMD, b1 `UC_FAULT` em falha, b2 reset rejeitado) |
| `0x015` | `PDP_INPUTS` | TX | 2 | 10 Hz | Telemetria dos pinos (bitfield, ver abaixo) |
| `0x016` | `PDP_ANALOG` | TX | 4 | 10 Hz | `[0..1]` DC_BUS_REF, `[2..3]` BAT_SENSING (contagens do ADC) |

`PDP_INPUTS`:

| Byte | b0 | b1 | b2 | b3 | b4 | b5 | b6 | b7 |
| :---: | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 0 | IMD_LED | BMS_LED | AIR-AUX | AIR+AUX | HV_ON | BUS_CHARGED | SAFETY_OK | DC_CONNECT |
| 1 | UC_FAULT (0 = falha) | HIGH_LIMIT | LOW_LIMIT | AIR- plausível | AIR+ plausível | shutdown CAN recebido | — | — |

### Reset remoto

- O reset só é aceito quando **não há alta tensão sendo aplicada ao inversor** (`SETUP`, `SAFETY_OFF`, `ERROR`). Em `PRECHARGE`/`RUNNING` o pedido é ignorado, a flag b2 de `PDP_STATE` sobe e `CanStats_t.reset_rejected` é incrementado.
- Depois de aceito, a PDP espera a fila de TX esvaziar (até `CAN_RESET_FLUSH_MS` = 20 ms) e chama `NVIC_SystemReset()`. No reset o `UC_FAULT` cai para falha pelo pull-down e a placa passa de novo pelo `SETUP`.

### Aviso de HAL error

Se alguma chamada da HAL falhar, `Error_Handler()` → `App_HalErrorHandler()`:

1. `UC_FAULT` em falha e os três LEDs acesos;
2. log no SWO com o endereço de quem chamou `Error_Handler()`;
3. se o FDCAN já estava rodando: envia `PDP_HAL_ERROR` a cada 100 ms (base de tempo pelo contador de ciclos, já que as interrupções estão desligadas) e lê o RX por *polling*, aceitando `PDP_RESET_CMD`.

Para descobrir onde foi o erro, procure o endereço de `PDP_HAL_ERROR` no `.map` ou com `arm-none-eabi-addr2line -e PDPACD.elf 0x0800XXXX`. Falhas antes do `CAN_Init()` (ex.: configuração de clock) não conseguem avisar via CAN: só os LEDs indicam.

### Detalhes da implementação (`CAN.c`)

- **TX**: fila em software de 16 quadros → FIFO de hardware (3 posições) em `CAN_Process()`. Nenhuma mensagem se perde quando várias são geradas no mesmo instante; descartes são contados em `CanStats_t`.
- **RX**: filtro de hardware *dual* aceita exatamente `0x010` e `0x011`; a ISR só copia o quadro para uma fila e a interpretação ocorre no laço principal.
- **Bus-off**: detectado e recuperado automaticamente (no máximo uma tentativa a cada 100 ms).
- **Retransmissão automática** habilitada.

---

## LEDs de status

Cada LED tem uma função fixa (implementação em `Leds.c`, tempos em `app_config.h`):

| LED | Função | Padrão |
| :--- | :--- | :--- |
| **LED1** (PA9) | Vida | Pisca a 1 Hz enquanto o firmware roda. Parado = firmware travado |
| **LED2** (PA8) | Alta tensão | Apagado: sem HV · **1 Hz**: HV presente fora de operação (descarregando) · **4 Hz**: `PRECHARGE` · **aceso**: `RUNNING` |
| **LED3** (PB15) | Falha | Apagado: sem falha · **aceso**: `SETUP` · **4 Hz**: BMS ou IMD em falha · **código N**: `ERROR` |
| **Os três acesos** | Fatal | HAL error ou exceção (HardFault etc.) |

**Código de erro no LED3:** N piscadas (250 ms aceso / 250 ms apagado), pausa de 1,5 s, repete. N é o **primeiro erro** (tabela de [códigos de erro](#códigos-de-erro)). Exemplo: 6 piscadas = `PRECHARGE_SLOW`.

---

## Arquitetura do código

```
Core/
├── Inc/
│   ├── app_config.h      ← TODOS os parâmetros ajustáveis (tempos, limiares, polaridades, debug)
│   ├── App.h             ← integração dos módulos + App_FatalSafeState() / HAL error
│   ├── Inputs.h          ← Inputs_t: retrato filtrado das entradas (sem HAL)
│   ├── State_Machine.h   ← estados, códigos de erro, API da máquina (sem HAL)
│   ├── CAN.h             ← IDs, payloads e API CAN
│   ├── Debug.h           ← logs, dumps e nomes legíveis
│   └── Leds.h            ← LEDs de status e código de piscadas
└── Src/
    ├── main.c            ← gerado pelo CubeMX; só chama App_Init() / App_Loop()
    ├── App.c             ← laço de 1 ms: entradas → CAN RX → máquina → saídas → eventos
    ├── Inputs.c          ← debounce das entradas digitais + média móvel do ADC (DMA)
    ├── State_Machine.c   ← lógica pura dos estados e plausibilidade
    ├── CAN.c             ← filas TX/RX, mensagens, filtro, bus-off, reset remoto, laço de HAL error
    ├── Debug.c           ← printf via ITM/SWO, logs de transição/erros/entradas
    ├── Leds.c
    └── stm32g4xx_it.c    ← ISRs geradas (handlers de falha forçam UC_FAULT)
tests/
└── test_state_machine.c  ← testes da máquina de estados no PC
docs/
├── especificacao_firmware_pdp_2027.md
└── PDP_2027.dbc
```

Princípios:

- **Lógica de segurança sem HAL**: `State_Machine.c` só recebe `Inputs_t` + tempo e devolve o estado. Por isso pode ser testada no PC.
- **Nada de lógica dentro de ISRs**: interrupções só copiam dados ou marcam flags; decisões acontecem no laço principal, de forma determinística.
- **Código da aplicação fora dos arquivos gerados**: `main.c` e `stm32g4xx_it.c` só têm chamadas dentro de blocos `USER CODE`, então regenerar pelo CubeMX é seguro.
- **Entradas por varredura a 1 kHz com debounce de 5 ms**: as EXTIs do `.ioc` estão configuradas só para borda de subida (a queda de `SAFETY_OK` nunca geraria interrupção). Elas continuam ativas, mas apenas contam bordas para diagnóstico de ruído.

---

## Como compilar

### STM32CubeIDE

1. `File > Open Projects from File System…` e selecione esta pasta.
2. Abra o `PDPACD.ioc` e confira as configurações (ver TODO). Se regenerar, o código da aplicação é preservado.
3. `Project > Build Project` (configuração Debug ou Release).

### CMake (linha de comando / VS Code)

Requer `cmake`, `ninja` e `arm-none-eabi-gcc` no `PATH` (o do CubeIDE fica em `STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/tools/bin`).

```powershell
cmake --preset Debug
```

```powershell
cmake --build build/Debug
```

Uso atual de memória: Debug ≈ 40 KB de flash / 3,3 KB de RAM; Release ≈ 17 KB / 2,9 KB.

---

## Testes no PC

A máquina de estados é testada com uma simulação da planta (contatoras com atraso mecânico) rodando a 1 ms por passo. Cobre caminho normal (incluindo `UC_FAULT` em falha durante o `SETUP`), falhas de setup (inclusive `SAFETY_OK` alto), espera por BMS/IMD, pré-carga lenta e por tempo, aborto da pré-carga, plausibilidade das duas AIRs (incluindo AIR+ soldada), shutdown com barramento carregado, saídas de `RUNNING`, falha de descarga, regras do reset remoto, shutdown via CAN travado e overflow do contador de ms.

```powershell
gcc -std=c11 -Wall -Wextra -ICore/Inc tests/test_state_machine.c Core/Src/State_Machine.c -o tests/build/test_sm.exe; ./tests/build/test_sm.exe
```

Resultado atual: **85 verificações, 0 falhas**.

---

## Debug

Com `DEBUG_MODE = 1` (padrão em builds Debug) o firmware escreve logs via **ITM/SWO** — não é preciso UART:

1. `Debug Configurations > Debugger`: habilite **Serial Wire Viewer (SWV)** com *Core Clock* = 64 MHz.
2. `Window > Show View > SWV > SWV ITM Data Console`, habilite a porta 0 e clique em *Start Trace*.

Exemplo de saída:

```
========================================
 PDP 2027 - firmware (STM32G473)
 build: Dec 14 2026 10:00:00
========================================
reset: PIN
[     102] STATE SETUP -> SAFETY_OFF
[    3500] IN  safety_ok: 0 -> 1
[    3500] STATE SAFETY_OFF -> PRECHARGE
[    8501] STATE PRECHARGE -> ERROR
[    8501]   falha em PRECHARGE, primeiro erro: PRECHARGE_SLOW_50PCT_5S
[    8501]   erro  6: PRECHARGE_SLOW_50PCT_5S
```

Funções disponíveis (`Debug.h`): `DBG_LOG()`, `Debug_LogTransition()`, `Debug_LogErrors()`, `Debug_DumpInputs()` (a cada `DEBUG_DUMP_PERIOD_MS`), log de toda mudança de entrada digital, `Debug_LogCanFrame()` (com `DEBUG_CAN_VERBOSE = 1`) e causa do último reset no boot (pino, BOR, watchdog, software).

Também úteis no *Live Expressions* do CubeIDE: `s_inputs` (Inputs.c), `s_state`/`s_error_mask` (State_Machine.c) e `s_stats` (CAN.c).

O modo debug **só adiciona logs**: não altera a lógica nem bloqueia o envio CAN. Em Release (`DEBUG_MODE = 0`) as funções viram stubs vazios.

---

## Definições confirmadas com a equipe

Pontos da especificação que eram ambíguos e foram definidos (parâmetros em `app_config.h`):

1. **`UC_FAULT`: baixo = falha.** Há um pull-down externo, então a placa já liga em falha. O firmware mantém a falha durante o `SETUP` e leva o pino para alto (sem falha) só depois que as verificações passam. O rearme do circuito de falta é manual, no hardware. O pino passou de *open-drain + pull-up* para **push-pull sem pull** (em open-drain o nível alto dependeria do pull-up interno brigando com o pull-down externo).
2. **AIR+:** a bobina é alimentada pelo shutdown, então a regra é **AIR+ fechada ⇔ `SAFETY_OK && BUS_CHARGED`**.
3. **Master switch desligada no boot:** `SAFETY_OK` é baixo ao ligar. Como o `UC_FAULT` também mantém o shutdown aberto no `SETUP`, `SAFETY_OK` alto nessa fase é erro (`SAFETY_OK_AT_SETUP`), e AIR fechada no `SETUP` indica contatora soldada.
4. **Falha de descarga:** `HV_ON` alto por mais de `DISCHARGE_TIMEOUT_MS` (5 s) em `SAFETY_OFF` → `ERROR`.
5. **IDs CAN** a partir de `0x010`, com reset remoto e aviso de HAL error.
6. **Código de piscadas** dos LEDs definido (seção [LEDs de status](#leds-de-status)).

Interpretações que continuam valendo:

- **BMS/IMD no Setup:** a placa **permanece em `SETUP`** aguardando os sinais limparem (flag no CAN e LED3 a 4 Hz), sem ir para `ERROR`.
- **`SAFETY_OK` cai durante a pré-carga:** volta para `SAFETY_OFF` (pré-carga abortada, sem erro).
- **`RUNNING` → `SAFETY_OFF`** também quando `BUS_CHARGED` cai ou BMS/IMD acusam falha.
- **`BAT_SENSING > 0`:** mantido o limiar de 200 contagens do código original (`BAT_SENSING_THRESHOLD`), que precisa ser calibrado.

---

## TODO

### Confirmado com a equipe / hardware
- [x] Polaridade do `UC_FAULT`: baixo = falha, pull-down externo, falha durante o `SETUP`
- [x] Regra da AIR+: bobina alimentada pelo shutdown, plausibilidade depende de `SAFETY_OK`
- [x] Master switch desligada no boot (`SAFETY_OK` baixo no `SETUP`)
- [x] Falha de descarga por `HV_ON` em `SAFETY_OFF`
- [x] IDs e payloads CAN (a partir de `0x010`)
- [x] Código de piscadas dos LEDs
- [x] Reset remoto via CAN e aviso de HAL error

### Ainda a definir
- [ ] Comportamento de `BUS_CHARGED_HIGH_LIMIT` e `BUS_CHARGED_LOW_LIMIT` (hoje só telemetria)
- [ ] Confirmar o tempo de descarga exigido pelo regulamento vigente (`DISCHARGE_TIMEOUT_MS` = 5 s)
- [ ] Confirmar se o `SAFETY_OK` é medido depois do contato do `UC_FAULT` no shutdown (premissa do erro `SAFETY_OK_AT_SETUP`)
- [ ] Validar os IDs `0x010`–`0x016` contra os demais nós do barramento (conflitos de ID)

### Calibração
- [ ] `BAT_SENSING_THRESHOLD` com o divisor resistivo real
- [ ] Confirmar que `DC_BUS_REF` e `BAT_SENSING` têm a mesma escala (a comparação de 50% usa as contagens brutas)
- [ ] Avaliar ADC em 12 bits (hoje 8 bits ≈ 1,3 V de resolução a cada 330 V de fundo de escala)
- [ ] `PLAUS_DELAY_MS` a partir do tempo real de operação das contatoras
- [ ] `INPUT_DEBOUNCE_MS` conforme o ruído medido (contadores de borda das EXTIs ajudam)

### Firmware
- [ ] Watchdog independente (IWDG). Atenção: o laço de HAL error precisa continuar alimentando-o (ou o reset por watchdog substitui a espera pelo comando CAN)
- [ ] Remover TIM2 e TIM3 do `.ioc` (não usados) e revisar/desativar as EXTIs
- [ ] Ponto de amostragem do CAN está em 50% (Seg1 = 3, Seg2 = 4). Sugestão: prescaler 8, Seg1 = 13, Seg2 = 2 → 500 kbit/s com amostragem em 87,5%
- [ ] Avaliar `FrameFormat = CLASSIC` no FDCAN2 (hoje FD sem BRS, funciona mas não é necessário)
- [ ] Ligar a saída SWO (PB3) no `.ioc` (*Debug: Trace Asynchronous Sw*) ou adicionar saída de debug por UART
- [ ] Avisar via CAN também nas exceções (HardFault etc.), hoje só LEDs + `UC_FAULT`

### Validação
- [ ] Abrir o `PDPACD.ioc` no CubeMX, conferir as mudanças e regenerar
- [ ] Medir o `UC_FAULT` no boot: deve ficar baixo durante o `SETUP` e subir após ~100 ms
- [ ] Teste em bancada de cada transição e de cada código de erro (conferir as piscadas do LED3)
- [ ] Verificar no osciloscópio o tempo entre falha e abertura do `UC_FAULT`
- [ ] Testar shutdown, reset remoto (aceito e rejeitado), aviso de HAL error e recuperação de bus-off
