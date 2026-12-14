# PDP 2027 — Firmware da Placa de Pré-carga e Descarga

Firmware da **PDP 2027** (STM32G473CET6), placa responsável por supervisionar a energização do sistema de alta tensão (HV) do veículo: verifica as condições iniciais, acompanha a pré-carga dos capacitores do inversor, valida o estado das contatoras (AIRs) e **abre o shutdown circuit** (`UC_FAULT`) em caso de falha.

> ⚠️ **Sistema de segurança.** Este código foi compilado e testado em simulação no PC, mas **ainda não foi validado em hardware**. Veja a seção [TODO](#todo) antes de usar no carro.

- Especificação: [`docs/especificacao_firmware_pdp_2027.md`](docs/especificacao_firmware_pdp_2027.md) (versão atual) e [`docs/PDP 2027.md`](docs/PDP%202027.md) (rascunho antigo)
- Protocolo CAN (proposta): [`docs/PDP_2027.dbc`](docs/PDP_2027.dbc)

---

## Sumário

- [Visão geral](#visão-geral)
- [Pinout](#pinout)
- [Máquina de estados](#máquina-de-estados)
- [Plausibilidade das contatoras](#plausibilidade-das-contatoras)
- [Comunicação CAN](#comunicação-can)
- [Arquitetura do código](#arquitetura-do-código)
- [Como compilar](#como-compilar)
- [Testes no PC](#testes-no-pc)
- [Debug](#debug)
- [Decisões de interpretação da especificação](#decisões-de-interpretação-da-especificação)
- [Correções em relação ao código original](#correções-em-relação-ao-código-original)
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
| PA7 | `UC_FAULT` | Saída (open-drain, pull-up) | Abre o shutdown circuit (polaridade em `app_config.h`) |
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
    SETUP --> ERROR : BAT_SENSING baixo / DC_CONNECT=0 /\nAIR fechada / ADC sem dados
    SAFETY_OFF --> PRECHARGE : SAFETY_OK=1
    PRECHARGE --> RUNNING : BUS_CHARGED=1
    PRECHARGE --> SAFETY_OFF : SAFETY_OK=0
    PRECHARGE --> ERROR : 5 s: DC_BUS_REF < 50% BAT\n10 s: sem BUS_CHARGED
    RUNNING --> SAFETY_OFF : SAFETY_OK=0 / BUS_CHARGED=0 /\nBMS / IMD
    ERROR --> [*] : só com reset do MCU
    note right of ERROR
        De qualquer estado:
        plausibilidade das AIRs
        ou shutdown via CAN
    end note
```

| Estado | Valor CAN | `UC_FAULT` | Descrição |
| :--- | :---: | :---: | :--- |
| `SETUP` | 0 | ok | Espera `SETUP_SETTLE_MS` (100 ms) para filtros estabilizarem e faz as verificações iniciais |
| `SAFETY_OFF` | 1 | ok | Aguarda a master switch (`SAFETY_OK`) |
| `PRECHARGE` | 2 | ok | Janela de 10 s; verificação de 50% em 5 s |
| `RUNNING` | 3 | ok | Veículo pronto |
| `ERROR` | 4 | **falha** | Shutdown aberto. Travado até reset |

Regras gerais:

- Erros têm prioridade sobre transições normais no mesmo ciclo.
- Vários erros simultâneos são acumulados numa máscara de bits (`ErrorCode_t`) e o **primeiro erro** é guardado como causa raiz provável.
- `ERROR` é *latched*: só sai com reset do microcontrolador (volta para `SETUP`).
- `UC_FAULT` é reescrito a cada ciclo de 1 ms a partir do estado; `Error_Handler()` e os handlers de exceção (HardFault etc.) também forçam a falha.

### Códigos de erro

| Código | Nome | Quando |
| :---: | :--- | :--- |
| 1 | `BAT_SENSING_LOW` | Setup: `BAT_SENSING ≤ BAT_SENSING_THRESHOLD` |
| 2 | `DC_CONNECT_OFF` | Setup: conector do inversor desconectado |
| 3 | `AIR_CLOSED_AT_SETUP` | Setup: AIR- ou AIR+ fechada |
| 4 | `PLAUS_AIR_MINUS` | AIR- diverge do esperado por mais de `PLAUS_DELAY_MS` |
| 5 | `PLAUS_AIR_PLUS` | AIR+ diverge do esperado por mais de `PLAUS_DELAY_MS` |
| 6 | `PRECHARGE_SLOW` | Em 5 s, `DC_BUS_REF < 50% BAT_SENSING` |
| 7 | `PRECHARGE_TIMEOUT` | Em 10 s, `BUS_CHARGED` não subiu |
| 8 | `CAN_SHUTDOWN` | Recebido comando de shutdown via CAN |
| 9 | `ADC_NOT_READY` | Setup: ADC sem amostras |
| 10 | `INTERNAL` | Estado inválido (corrupção de memória) |

---

## Plausibilidade das contatoras

Os auxiliares das AIRs têm lógica invertida (0 = fechada); `Inputs.c` converte para `air_minus_closed` / `air_plus_closed`. A cada 1 ms:

| Contatora | Deve estar fechada quando |
| :--- | :--- |
| AIR- | `SAFETY_OK == 1` |
| AIR+ | `SAFETY_OK == 1 && BUS_CHARGED == 1` (ver [decisões](#decisões-de-interpretação-da-especificação)) |

Uma divergência só vira **erro** se persistir por `PLAUS_DELAY_MS` (100 ms). Isso cobre o tempo mecânico de fechamento/abertura após mudanças em `SAFETY_OK` ou `BUS_CHARGED` e também filtra ruído. A plausibilidade continua sendo calculada em `ERROR` para a telemetria mostrar o estado real.

---

## Comunicação CAN

Todos os payloads são **little-endian (Intel)**. Os IDs e formatos abaixo são uma **proposta** — ajuste com a equipe e atualize `CAN.h` + `docs/PDP_2027.dbc`.

| ID | Nome | Dir. | DLC | Envio | Conteúdo |
| :--- | :--- | :---: | :---: | :--- | :--- |
| `0x320` | `SHUTDOWN_CMD` | RX | ≥1 | — | `[0] = 0xA5` → PDP vai para `ERROR` |
| `0x321` | `PDP_ERROR` | TX | 4 | 10 Hz + ao entrar em `ERROR` | `[0..1]` máscara de erros, `[2]` primeiro erro, `[3]` estado da falha (`0xFF` = nenhuma) |
| `0x322` | `PDP_STATE` | TX | 5 | 10 Hz + a cada transição | `[0]` estado, `[1]` anterior, `[2..3]` tempo no estado (×100 ms), `[4]` flags (b0 aguardando BMS/IMD, b1 UC_FAULT ativo) |
| `0x323` | `PDP_INPUTS` | TX | 2 | 10 Hz | Telemetria dos pinos (bitfield, ver abaixo) |
| `0x324` | `PDP_ANALOG` | TX | 4 | 10 Hz | `[0..1]` DC_BUS_REF, `[2..3]` BAT_SENSING (contagens do ADC) |

`PDP_INPUTS`:

| Byte | b0 | b1 | b2 | b3 | b4 | b5 | b6 | b7 |
| :---: | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 0 | IMD_LED | BMS_LED | AIR-AUX | AIR+AUX | HV_ON | BUS_CHARGED | SAFETY_OK | DC_CONNECT |
| 1 | UC_FAULT | HIGH_LIMIT | LOW_LIMIT | AIR- plausível | AIR+ plausível | shutdown CAN recebido | — | — |

Detalhes da implementação (`CAN.c`):

- **TX**: fila em software de 16 quadros → FIFO de hardware (3 posições) em `CAN_Process()`. Nenhuma mensagem se perde quando várias são geradas no mesmo instante; descartes são contados em `CanStats_t`.
- **RX**: filtro de hardware aceita apenas `0x320`; a ISR só copia o quadro para uma fila e a interpretação ocorre no laço principal.
- **Bus-off**: detectado e recuperado automaticamente (no máximo uma tentativa a cada 100 ms).
- **Retransmissão automática** habilitada.
- **"Placa iniciou"**: a primeira mensagem `PDP_STATE` (estado `SETUP`) é enviada logo após a inicialização.

---

## Arquitetura do código

```
Core/
├── Inc/
│   ├── app_config.h      ← TODOS os parâmetros ajustáveis (tempos, limiares, polaridades, debug)
│   ├── App.h             ← integração dos módulos + App_ForceFaultOutput()
│   ├── Inputs.h          ← Inputs_t: retrato filtrado das entradas (sem HAL)
│   ├── State_Machine.h   ← estados, códigos de erro, API da máquina (sem HAL)
│   ├── CAN.h             ← IDs, payloads e API CAN
│   ├── Debug.h           ← logs, dumps e nomes legíveis
│   └── Leds.h            ← LEDs de status (provisório)
└── Src/
    ├── main.c            ← gerado pelo CubeMX; só chama App_Init() / App_Loop()
    ├── App.c             ← laço de 1 ms: entradas → CAN RX → máquina → saídas → eventos
    ├── Inputs.c          ← debounce das entradas digitais + média móvel do ADC (DMA)
    ├── State_Machine.c   ← lógica pura dos estados e plausibilidade
    ├── CAN.c             ← filas TX/RX, mensagens, filtro, bus-off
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

Uso atual de memória: Debug ≈ 38 KB de flash / 3,3 KB de RAM; Release ≈ 17 KB / 2,9 KB.

---

## Testes no PC

A máquina de estados é testada com uma simulação da planta (contatoras com atraso mecânico) rodando a 1 ms por passo. Cobre caminho normal, falhas de setup, espera por BMS/IMD, pré-carga lenta e por tempo, aborto da pré-carga, plausibilidade das duas AIRs (incluindo AIR+ soldada), shutdown com barramento carregado, saídas de `RUNNING`, shutdown via CAN travado e overflow do contador de ms.

```powershell
gcc -std=c11 -Wall -Wextra -ICore/Inc tests/test_state_machine.c Core/Src/State_Machine.c -o tests/build/test_sm.exe; ./tests/build/test_sm.exe
```

Resultado atual: **62 verificações, 0 falhas**.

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

## Decisões de interpretação da especificação

A especificação tem alguns pontos ambíguos ou contraditórios. As escolhas abaixo estão isoladas em `app_config.h` e **precisam ser confirmadas** pela equipe:

1. **Polaridade do `UC_FAULT`** — a tabela de pinout diz "Alto = Falha", mas a máquina de estados diz "Erro: `UC_FAULT` = 0". Foi adotado **alto = falha** (`UC_FAULT_FAULT_LEVEL = 1`), igual ao código original e fail-safe: com o MCU em reset o pino fica em alta impedância e o pull-up leva a linha para falha.
2. **Regra da AIR+** — a especificação diz "AIR+ fechada ⇔ `BUS_CHARGED`". Foi adotado **`SAFETY_OK && BUS_CHARGED`** (`PLAUS_AIRP_REQUIRES_SAFETY = 1`, como o código original no TIM3): quando o shutdown abre com o barramento ainda carregado, `BUS_CHARGED` continua alto enquanto a AIR+ abre, e a regra literal geraria um falso erro.
3. **BMS/IMD no Setup** — a especificação pede que eles estejam sem erro, mas também diz para ignorar esses erros na transição para `ERROR`. Implementado: a placa **permanece em `SETUP`** aguardando os sinais limparem (flag no CAN e LED3 piscando), sem ir para `ERROR`.
4. **`SAFETY_OK` cai durante a pré-carga** — não especificado; implementado como volta para `SAFETY_OFF` (pré-carga abortada, sem erro).
5. **`RUNNING` → `SAFETY_OFF`** também quando `BUS_CHARGED` cai ou BMS/IMD acusam falha ("sinais de falta").
6. **`BAT_SENSING > 0`** — mantido o limiar de 200 contagens do código original (`BAT_SENSING_THRESHOLD`), que precisa ser calibrado.

---

## Correções em relação ao código original

O primeiro commit do repositório preserva o código original. Problemas encontrados e corrigidos:

| # | Problema | Efeito |
| :---: | :--- | :--- |
| 1 | `CAN.h/.c` usavam `hfdcan1`, mas a placa usa **FDCAN2** (PB12/PB13) | Não compilava |
| 2 | `__io_putchar` usava `hlpuart1`, que não existe no `.ioc` | Não compilava |
| 3 | `CAN.c` e `State_Machine.c` não estavam no `CMakeLists.txt` | Build CMake incompleto |
| 4 | Os dois ranks do ADC estavam no **canal 1** | `BAT_SENSING` (PA1/IN2) nunca era lido |
| 5 | TIM6 com `TRGO = RESET` e `Adc_Start()` nunca chamada (e iniciava o TIM3) | ADC nunca disparava |
| 6 | DMA do ADC em modo normal e `DMAContinuousRequests = DISABLE` | Só uma conversão |
| 7 | `MovAvg_t.buf[2]` com média de 8 amostras | **Estouro de buffer** (corrompia memória) |
| 8 | Média dividia por 16 a mais (conversão 12→8 bits com ADC já em 8 bits) | Leituras 16× menores |
| 9 | ISR do `BMS_LED` gravava em `imd_led` | Falha do BMS nunca vista |
| 10 | EXTIs só em borda de subida | Queda de `SAFETY_OK`/`BUS_CHARGED` nunca detectada |
| 11 | `flag` do laço principal só era setado pelo TIM3 (iniciado apenas por EXTI) | Máquina de estados praticamente não rodava |
| 12 | `check_errors()` sem `return` e declarada `static inline` no header | Comportamento indefinido |
| 13 | `StdFiltersNbr = 0` no FDCAN e ID de RX igual ao próprio ID de erro (0x321) | Nenhum quadro recebido |
| 14 | `DEBUG_MODE` retornava antes de transmitir | Nada saía no CAN em Debug |
| 15 | `RUNNING` → erro não acionava `UC_FAULT` | Shutdown não abria |
| 16 | TIM2 com período de 100 s (comentário dizia 10 s) | Pré-carga com tempo errado (agora por software) |
| 17 | `#include` fora de bloco `USER CODE` em `stm32g4xx_it.c` | Seria apagado ao regenerar |

Alterações de configuração feitas em `main.c`/`stm32g4xx_hal_msp.c` **e espelhadas no `PDPACD.ioc`**: ADC rank 2 → canal 2, `DMAContinuousRequests = ENABLE`, DMA circular, TIM6 `TRGO = Update`, FDCAN2 `StdFiltersNbr = 1` e `AutoRetransmission = ENABLE`.

---

## TODO

### Confirmar com a equipe / hardware
- [ ] Polaridade do `UC_FAULT` (contradição na especificação) — `UC_FAULT_FAULT_LEVEL`
- [ ] Regra da AIR+ (`PLAUS_AIRP_REQUIRES_SAFETY`) e se a bobina da AIR+ é alimentada pelo shutdown
- [ ] Setup com a master switch já ligada no boot: a AIR- fecha e o Setup acusa `AIR_CLOSED_AT_SETUP`. Avaliar manter o shutdown aberto durante o Setup (detecta AIR soldada sem esse falso positivo)
- [ ] Comportamento desejado de `BUS_CHARGED_HIGH_LIMIT`, `BUS_CHARGED_LOW_LIMIT` e `HV_ON` (hoje só telemetria). Ideia: `HV_ON` alto por muito tempo em `SAFETY_OFF` = falha de descarga
- [ ] IDs e payloads CAN definitivos (e o formato do comando de shutdown); atualizar `CAN.h` e `docs/PDP_2027.dbc`
- [ ] Código de piscadas dos LEDs de status (hoje provisório em `Leds.c`)
- [ ] Reset remoto via CAN? A especificação só prevê sair de `ERROR` com reinício da placa

### Calibração
- [ ] `BAT_SENSING_THRESHOLD` com o divisor resistivo real
- [ ] Confirmar que `DC_BUS_REF` e `BAT_SENSING` têm a mesma escala (a comparação de 50% usa as contagens brutas)
- [ ] Avaliar ADC em 12 bits (hoje 8 bits ≈ 1,3 V de resolução a cada 330 V de fundo de escala)
- [ ] `PLAUS_DELAY_MS` a partir do tempo real de operação das contatoras
- [ ] `INPUT_DEBOUNCE_MS` conforme o ruído medido (contadores de borda das EXTIs ajudam)

### Firmware
- [ ] Watchdog independente (IWDG) — hoje o firmware não se recupera de um travamento
- [ ] Remover TIM2 e TIM3 do `.ioc` (não usados) e revisar/desativar as EXTIs
- [ ] Ponto de amostragem do CAN está em 50% (Seg1 = 3, Seg2 = 4). Sugestão: prescaler 8, Seg1 = 13, Seg2 = 2 → 500 kbit/s com amostragem em 87,5%
- [ ] Avaliar `FrameFormat = CLASSIC` no FDCAN2 (hoje FD sem BRS, funciona mas não é necessário)
- [ ] Ligar a saída SWO (PB3) no `.ioc` (*Debug: Trace Asynchronous Sw*) para não depender da configuração padrão do pino

### Validação
- [ ] Abrir o `PDPACD.ioc` no CubeMX, conferir as mudanças e regenerar
- [ ] Teste em bancada de cada transição e de cada código de erro
- [ ] Verificar no osciloscópio o tempo entre falha e abertura do `UC_FAULT`
- [ ] Testar recepção do comando de shutdown e recuperação de bus-off
