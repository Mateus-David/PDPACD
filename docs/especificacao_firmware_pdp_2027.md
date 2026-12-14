# Projetos/PDP_2027

## 1. Definição de Pinout

A tabela abaixo descreve o mapeamento de pinos do microcontrolador, suas respectivas direções e funções no sistema.

| Pino | Nome | Tipo | Função e Lógica |
| :--- | :--- | :--- | :--- |
| **PA0** | `DC_BUS_REF` | ADC | Leitura da tensão escalonada dos inversores. |
| **PA1** | `BAT_SENSING` | ADC | Leitura da tensão escalonada da bateria HV. |
| **PA3** | `HV_ON` | Entrada GPIO | Indica se há mais de 60V nos inversores (Alto = Presença de tensão). |
| **PA4** | `BUS_CHARGED` | Entrada (EXTI4)| Indica se a tensão do inversor atingiu pelo menos 90% da tensão da bateria (Alto = Atingiu 90%). |
| **PA5** | `IMD_LED` | Entrada (EXTI5)| Indica ativação do erro do IMD (Alto = Falha no IMD). |
| **PA6** | `BMS_LED` | Entrada (EXTI6)| Indica ativação do erro do BMS (Alto = Falha no BMS). |
| **PA7** | `UC_FAULT` | Saída GPIO | Sinal de indicação de erro da placa. Abre o circuito de shutdown (Alto = Falha). |
| **PA8** | `STATUS_LED_2` | Saída GPIO | LED de status 2 (A definir código de piscada/erros). |
| **PA9** | `STATUS_LED_1` | Saída GPIO | LED de status 1 (A definir código de piscada/erros). |
| **PB0** | `AIR-AUX` | Entrada (EXTI0)| Confirmação de acionamento do Relé Negativo (AIR-) (Baixo = Relé fechado). |
| **PB1** | `SAFETY_OK` | Entrada (EXTI1)| Indica o estado do circuito de shutdown (Baixo = Circuito aberto). |
| **PB2** | `AIR+AUX` | Entrada (EXTI2)| Confirmação de acionamento do Relé Positivo (AIR+) (Baixo = Relé fechado). |
| **PB10** | `BUS_CHARGED_HIGH_LIMIT`| Entrada GPIO | Indica se a tensão do inversor ultrapassou o limite superior (Lógica positiva). |
| **PB12** | `CAN1_RX` | Comunicação | Recepção de dados CAN 1. |
| **PB13** | `CAN1_TX` | Comunicação | Transmissão de dados CAN 1. |
| **PB15** | `STATUS_LED_3` | Saída GPIO | LED de status 3 (A definir código de piscada/erros). |
| **PC13** | `BUS_CHARGED_LOW_LIMIT` | Entrada GPIO | Indica se a tensão do inversor ultrapassou o limite inferior (Lógica positiva). |
| **PC14** | `DC_CONNECT` | Entrada GPIO | Indica que o conector do inversor está conectado (Alto = Conectado). |

---

## 2. Máquina de Estados

### Estado 0: Setup
**Descrição:** Ocorre logo após a placa ser energizada. Responsável pelas verificações iniciais de segurança.
*   **Verificações:** 
    *   Tensão `BAT_SENSING` (ADC) > 0.
    *   `DC_CONNECT` (GPIO) em nível lógico alto (3.3V).
    *   Pinos de falha (`BMS_LED` e `IMD_LED`) devem estar sem erro.
    *   Ambos os AIRs devem estar abertos (desativados).
*   **Ações / Saídas:**
    *   `UC_FAULT`: 1
    *   `CAN`: Transmite mensagem informando que a placa iniciou.
    *   `LEDs`: *(A definir)*
*   **Transições:**
    *   ➔ **Vai para `Safety Off`:** Se todas as verificações forem bem-sucedidas.
    *   ➔ **Vai para `Erro`:** Se alguma verificação falhar, erro de plausibilidade nos AIRs, ou recebimento de mensagem CAN de shutdown. *(Nota: Ignorar erros prévios dos pinos BMS_LED e IMD_LED nesta transição específica).*

### Estado 1: Safety Off
**Descrição:** Sistema ocioso, aguardando o acionamento da master switch.
*   **Ações / Saídas:**
    *   `UC_FAULT`: 1
    *   `CAN`: Transmite mensagem informando que está aguardando a switch.
    *   `LEDs`: *(A definir)*
*   **Transições:**
    *   ➔ **Vai para `Pré-carga`:** Quando o sinal `SAFETY_OK` for ativado.
    *   ➔ **Vai para `Erro`:** Em caso de erro de plausibilidade nos AIRs ou recebimento de mensagem CAN de shutdown.

### Estado 2: Pré-carga
**Descrição:** Processo de pré-carregamento dos capacitores do inversor. Um timer de 10 segundos é iniciado.
*   **Verificações Críticas:**
    *   **Em 5s:** A tensão `DC_BUS_REF` deve ser pelo menos 50% da tensão de `BAT_SENSING`. Caso contrário, acusa erro de pré-carga.
    *   **Em 10s:** O sinal `BUS_CHARGED` deve estar em nível alto. Caso contrário, acusa falta de pré-carga.
*   **Ações / Saídas:**
    *   `UC_FAULT`: 1
    *   `CAN`: Transmite mensagem informando que está em pré-carga.
    *   `LEDs`: *(A definir)*
*   **Transições:**
    *   ➔ **Vai para `Rodando`:** Se o sinal `BUS_CHARGED` for ativado sem erros durante o tempo estabelecido.
    *   ➔ **Vai para `Erro`:** Em caso de erro na rotina de pré-carga, erro de plausibilidade nos AIRs, ou recebimento de mensagem CAN de shutdown.

### Estado 3: Rodando
**Descrição:** O veículo está pronto para rodar. O sistema monitora ativamente falhas no circuito.
*   **Ações / Saídas:**
    *   `UC_FAULT`: 1
    *   `CAN`: Transmite mensagem informando que o estado é "Rodando".
    *   `LEDs`: *(A definir)*
*   **Transições:**
    *   ➔ **Vai para `Safety Off`:** Se o sinal `SAFETY_OK` cair ou houver sinais de falta (O safety sempre cairá se o BMS ou IMD acusarem falha).
    *   ➔ **Vai para `Erro`:** Em caso de erro de plausibilidade nos AIRs ou recebimento de mensagem CAN de shutdown.

### Estado 4: Erro
**Descrição:** Ocorre quando o sistema detecta uma falha crítica. O circuito de shutdown é aberto.
*   **Ações / Saídas:**
    *   `UC_FAULT`: 0 (Abre o circuito de shutdown).
    *   `CAN`: Transmite mensagem de estado de erro, detalhando qual falha ocorreu.
    *   `LEDs`: *(A definir)*
*   **Transições:**
    *   ➔ **Vai para `Safety Off`:** Apenas após o reinício/reset do sistema.

---

## 3. Mensagens Periódicas

*(Formato exato dos payloads a definir)*

### Mensagens CAN de Envio Fixo (Timer Periódico)
*   **Telemetria de Pinos:** Estado atual das seguintes variáveis: `IMD_LED`, `BMS_LED`, `AIR-AUX`, `AIR+AUX`, `HV_ON`, `BUS_CHARGED`, `SAFETY_OK`, `DC_CONNECT`, `UC_FAULT`.
*   **Status de Operação:** Estado atual da Máquina de Estados.

---

## 4. Sistema de Plausibilidade

Os pinos `AIR-AUX` e `AIR+AUX` monitoram os contatos auxiliares das contatoras de alta tensão. A lógica de leitura é invertida:
*   `0` (Baixo) = Contatora Fechada.
*   `1` (Alto) = Contatora Aberta.

O firmware deve validar constantemente as seguintes regras:

**1. Contatora Negativa (AIR-)**
Esta contatora deve fechar assim que o sinal `SAFETY_OK` estiver em nível alto.
*   Se `SAFETY_OK == 1`, então obrigatoriamente `AIR-AUX == 0`.
*   Se `SAFETY_OK == 0`, então obrigatoriamente `AIR-AUX == 1`.

**2. Contatora Positiva (AIR+)**
Esta contatora deve fechar assim que o sinal `BUS_CHARGED` estiver em nível alto.
*   Se `BUS_CHARGED == 1`, então obrigatoriamente `AIR+AUX == 0`.
*   Se `BUS_CHARGED == 0`, então obrigatoriamente `AIR+AUX == 1`.

**Tratamento de Falhas e Delays:**
*   Se qualquer sinal violar essas condições lógicas de operação, o sistema deve registrar **Erro de Plausibilidade** (transição imediata para o Estado 4: Erro).
*   *Atenção:* É necessário implementar um **delay de debouncing/confirmação** ao detectar mudanças nos sinais `BUS_CHARGED` ou `SAFETY_OK` para compensar o tempo mecânico de fechamento dos relés antes de acusar o erro.