// =============================================================================
//  Forno Elétrico Inteligente (Air Fryer) — Firmware do ESP32 (camada tempo real)
//  SEL0337 - Projetos em Sistemas Embarcados — Projeto Final, Parte 3 (Tema 3)
// -----------------------------------------------------------------------------
//  Responsabilidades do microcontrolador (ver README, seção 3.3):
//    * aquisição do sensor de temperatura (DS18B20 1-Wire / MAX6675 SPI / virtual)
//    * malha de controle (PID ou liga-desliga) e máquina de estados do cozimento
//    * acionamento do aquecedor (SSR, saída proporcional no tempo) e da ventoinha (PWM)
//    * intertravamentos de segurança (cesto, sobretemperatura, sensor, runaway,
//      botão de emergência, watchdog)
//    * comunicação UART/JSON com a Raspberry Pi (telemetria 1 Hz + comandos)
//
//  Organização em tarefas FreeRTOS (prioridade maior = mais urgente):
//
//   Tarefa            Núcleo  Prio  Período     Função
//   ----------------  ------  ----  ----------  -----------------------------------
//   tarefaAquecedor     1      5     20 ms      saída proporcional no tempo (SSR)
//   tarefaControle      1      4     1000 ms    FSM + PID + ventoinha + comandos
//   tarefaSensor        1      3     500 ms     leitura/validação do sensor
//   tarefaComunicacao   0      2     evento     UART2: RX de comandos, TX telemetria
//   tarefaSinalizacao   0      1     50 ms      LED de status e buzzer
//
//  Comunicação entre tarefas:
//   sensor  --(fila 1 elem., xQueueOverwrite = "caixa postal")--> controle
//   comunic.--(fila de comandos, 8)--> controle --(fila de respostas, 8)--> comunic.
//   controle--(caixa postal de telemetria + notificação)--> comunicação
//   ISR do botão --(xQueueSendFromISR)--> controle
//   controle --(variáveis protegidas por spinlock)--> aquecedor / sinalização
// =============================================================================
#include <Arduino.h>
#include <esp_task_wdt.h>

#if defined(__has_include)
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

#include "config.h"
#include "controlador.h"
#include "modelo_termico.h"
#include "protocolo.h"

#if SENSOR_TIPO == SENSOR_DS18B20
#include <DallasTemperature.h>
#include <OneWire.h>
#endif

using namespace forno;

// -----------------------------------------------------------------------------
// Tipos e objetos compartilhados
// -----------------------------------------------------------------------------
struct LeituraSensor {
  float temperatura;
  bool valida;
  uint32_t ms;
};

struct Resposta {
  char nome[16];
  Resultado resultado;
};

static QueueHandle_t g_caixaSensor;       // LeituraSensor (1 elemento, sobrescrita)
static QueueHandle_t g_filaComandos;      // Comando (8)
static QueueHandle_t g_filaRespostas;     // Resposta (8)
static QueueHandle_t g_caixaTelemetria;   // Telemetria (1 elemento, sobrescrita)

static TaskHandle_t g_hControle = nullptr;
static TaskHandle_t g_hComunicacao = nullptr;

// Estado compartilhado "leve" (escrito pelo controle, lido por outras tarefas)
static portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile float g_potencia = 0.0f;       // 0–100 %
static volatile uint8_t g_ventoinha = 0;       // 0–100 %
static volatile Estado g_estado = Estado::OCIOSO;
static volatile uint8_t g_bipes = 0;           // pedidos de bipe para a sinalização
static volatile bool g_bipeLongo = false;
static volatile bool g_inserirAlimento = false;  // só para SENSOR_SIMULADO
static volatile bool g_removerAlimento = false;

static Comando g_cmdEmergencia;  // pré-montado: enviado pela ISR do botão

// -----------------------------------------------------------------------------
// Utilitários
// -----------------------------------------------------------------------------
static inline bool cestoFechado() {
#if USAR_CHAVE_CESTO
  return digitalRead(PINO_CESTO) == LOW;  // chave fecha para GND
#else
  return true;
#endif
}

static void pwmIniciar(uint8_t pino, uint8_t canal, uint32_t freq, uint8_t bits) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)canal;
  ledcAttach(pino, freq, bits);
#else
  ledcSetup(canal, freq, bits);
  ledcAttachPin(pino, canal);
#endif
}

static void pwmEscrever(uint8_t pino, uint8_t canal, uint32_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)canal;
  ledcWrite(pino, duty);
#else
  (void)pino;
  ledcWrite(canal, duty);
#endif
}

static void wdtIniciar() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t cfg;
  cfg.timeout_ms = TIMEOUT_WDT_S * 1000;
  cfg.idle_core_mask = 0;
  cfg.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);
#else
  esp_task_wdt_init(TIMEOUT_WDT_S, true);  // reconfigura se já iniciado (IDF 4.4)
#endif
}

static void pedirBipes(uint8_t n, bool longo) {
  portENTER_CRITICAL(&g_mux);
  g_bipes = n;
  g_bipeLongo = longo;
  portEXIT_CRITICAL(&g_mux);
}

// -----------------------------------------------------------------------------
// Sensores
// -----------------------------------------------------------------------------
#if SENSOR_TIPO == SENSOR_DS18B20
static OneWire g_oneWire(PINO_DS18B20);
static DallasTemperature g_ds18b20(&g_oneWire);
static DeviceAddress g_endDs18b20;
static bool g_ds18b20Presente = false;

static void sensorIniciar() {
  g_ds18b20.begin();
  g_ds18b20Presente = g_ds18b20.getAddress(g_endDs18b20, 0);
  if (g_ds18b20Presente) {
    g_ds18b20.setResolution(g_endDs18b20, 11);  // 0,125 °C; conversão de 375 ms
    g_ds18b20.setWaitForConversion(false);      // não bloqueia a tarefa
  }
  Serial.printf("[SENSOR] DS18B20 %s\n", g_ds18b20Presente ? "encontrado" : "NAO encontrado");
}

// Dispara a conversão, espera sem bloquear a CPU e lê.
static bool sensorLer(float& t) {
  if (!g_ds18b20Presente) {
    g_ds18b20Presente = g_ds18b20.getAddress(g_endDs18b20, 0);  // tenta reconectar
    if (!g_ds18b20Presente) return false;
    g_ds18b20.setResolution(g_endDs18b20, 11);
    g_ds18b20.setWaitForConversion(false);
  }
  g_ds18b20.requestTemperaturesByAddress(g_endDs18b20);
  vTaskDelay(pdMS_TO_TICKS(400));  // > 375 ms (11 bits)
  t = g_ds18b20.getTempC(g_endDs18b20);
  if (t == DEVICE_DISCONNECTED_C) {
    g_ds18b20Presente = false;
    return false;
  }
  return true;
}

#elif SENSOR_TIPO == SENSOR_MAX6675
static void sensorIniciar() {
  pinMode(PINO_MAX6675_CS, OUTPUT);
  pinMode(PINO_MAX6675_SCK, OUTPUT);
  pinMode(PINO_MAX6675_SO, INPUT);
  digitalWrite(PINO_MAX6675_CS, HIGH);
  digitalWrite(PINO_MAX6675_SCK, LOW);
  Serial.println("[SENSOR] MAX6675 (termopar K)");
}

// Leitura de 16 bits do MAX6675 (SPI somente leitura, implementado por software).
static bool sensorLer(float& t) {
  vTaskDelay(pdMS_TO_TICKS(250));  // conversão interna leva até 220 ms
  uint16_t v = 0;
  digitalWrite(PINO_MAX6675_CS, LOW);
  delayMicroseconds(10);
  for (int i = 15; i >= 0; --i) {
    digitalWrite(PINO_MAX6675_SCK, HIGH);
    delayMicroseconds(5);
    if (digitalRead(PINO_MAX6675_SO)) v |= (1u << i);
    digitalWrite(PINO_MAX6675_SCK, LOW);
    delayMicroseconds(5);
  }
  digitalWrite(PINO_MAX6675_CS, HIGH);
  if (v & 0x0004) return false;  // bit D2 = termopar aberto
  t = (v >> 3) * 0.25f;
  return true;
}

#else  // SENSOR_SIMULADO
static ModeloTermico g_planta;
static void sensorIniciar() {
  g_planta.reiniciar(25.0f);
  Serial.println("[SENSOR] VIRTUAL (modelo termico no ESP32)");
}
static bool sensorLer(float& t) {
  vTaskDelay(pdMS_TO_TICKS(PERIODO_SENSOR_MS));
  float pot, ven;
  bool inserir, remover;
  portENTER_CRITICAL(&g_mux);
  pot = g_potencia;
  ven = g_ventoinha;
  inserir = g_inserirAlimento;
  remover = g_removerAlimento;
  g_inserirAlimento = false;
  g_removerAlimento = false;
  portEXIT_CRITICAL(&g_mux);
  if (inserir) g_planta.inserirAlimento(5.0f);
  if (remover) g_planta.removerAlimento();
  g_planta.passo(PERIODO_SENSOR_MS / 1000.0f, pot, ven, !cestoFechado());
  t = g_planta.lerSensor();
  return true;
}
#endif

// -----------------------------------------------------------------------------
// ISR do botão de emergência
// -----------------------------------------------------------------------------
static void IRAM_ATTR isrBotaoParada() {
  static TickType_t ultimo = 0;
  const TickType_t agora = xTaskGetTickCountFromISR();
  if (agora - ultimo < pdMS_TO_TICKS(300)) return;  // debounce
  ultimo = agora;
  BaseType_t acordou = pdFALSE;
  xQueueSendFromISR(g_filaComandos, &g_cmdEmergencia, &acordou);
  if (acordou) portYIELD_FROM_ISR();
}

// -----------------------------------------------------------------------------
// Tarefa: sensor (2 Hz)
// -----------------------------------------------------------------------------
static void tarefaSensor(void*) {
  esp_task_wdt_add(nullptr);
  sensorIniciar();
  float anterior = NAN;
#if SENSOR_TIPO == SENSOR_DS18B20
  bool primeiraDs = true;
#endif
  for (;;) {
    LeituraSensor l;
    float t = NAN;
    l.valida = sensorLer(t);
#if SENSOR_TIPO == SENSOR_DS18B20
    // 85,0 °C é o valor de reset do DS18B20: a primeira leitura pode vir assim.
    if (l.valida && primeiraDs && t == 85.0f) l.valida = false;
    if (l.valida) primeiraDs = false;
#endif
    // Plausibilidade: descarta saltos fisicamente impossíveis.
    if (l.valida && !isnan(anterior) && fabsf(t - anterior) > SALTO_MAXIMO_C) {
      l.valida = false;
      anterior = NAN;  // aceita a próxima (se for persistente, era real)
    } else if (l.valida) {
      anterior = t;
    }
    l.temperatura = t;
    l.ms = millis();
    xQueueOverwrite(g_caixaSensor, &l);
    esp_task_wdt_reset();
  }
}

// -----------------------------------------------------------------------------
// Tarefa: aquecedor — saída proporcional no tempo (janela de 2 s, passo 20 ms)
// Um SSR com detecção de zero só comuta na passagem por zero da rede, então
// a modulação é feita em uma janela lenta (2 s = 100/120 semiciclos em 50/60 Hz).
// -----------------------------------------------------------------------------
static void tarefaAquecedor(void*) {
  esp_task_wdt_add(nullptr);
  pinMode(PINO_AQUECEDOR, OUTPUT);
  digitalWrite(PINO_AQUECEDOR, LOW);
  TickType_t ultimo = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(PERIODO_AQUECEDOR_MS));
    float pot;
    Estado est;
    portENTER_CRITICAL(&g_mux);
    pot = g_potencia;
    est = g_estado;
    portEXIT_CRITICAL(&g_mux);
    const uint32_t fase = millis() % JANELA_AQUECEDOR_MS;
    bool ligar = fase < static_cast<uint32_t>(pot * JANELA_AQUECEDOR_MS / 100.0f);
    // Intertravamentos locais e rápidos (independentes do período de 1 s):
    if (!cestoFechado() || est == Estado::FALHA) ligar = false;
    digitalWrite(PINO_AQUECEDOR, ligar ? HIGH : LOW);
    esp_task_wdt_reset();
  }
}

// -----------------------------------------------------------------------------
// Tarefa: controle (1 Hz) — dona do objeto ControladorForno
// -----------------------------------------------------------------------------
static void processarComando(ControladorForno& ctl, const Comando& cmd) {
  const Resultado r = executarComando(ctl, cmd);
  Resposta resp;
  strncpy(resp.nome, cmd.nome, sizeof(resp.nome));
  resp.nome[sizeof(resp.nome) - 1] = '\0';
  resp.resultado = r;
  xQueueSend(g_filaRespostas, &resp, 0);
  Serial.printf("[CTRL] comando %s -> %s\n", cmd.nome, ControladorForno::nomeResultado(r));
}

static void tarefaControle(void*) {
  esp_task_wdt_add(nullptr);

  ConfigForno cfg;
  cfg.tempMin = TEMP_SETPOINT_MIN;
  cfg.tempMax = TEMP_SETPOINT_MAX;
  cfg.tempCorte = TEMP_CORTE;
  cfg.tempResfriado = TEMP_RESFRIADO;
  static ControladorForno ctl(cfg);  // estático: fora da pilha da tarefa

  pwmIniciar(PINO_VENTOINHA, VENTOINHA_CANAL, VENTOINHA_FREQ_HZ, VENTOINHA_BITS);
  pwmEscrever(PINO_VENTOINHA, VENTOINHA_CANAL, 0);

  LeituraSensor leitura;
  leitura.temperatura = NAN;
  leitura.valida = false;
  leitura.ms = 0;
  Estado estadoAnterior = Estado::OCIOSO;
  const TickType_t periodo = pdMS_TO_TICKS(PERIODO_CONTROLE_MS);
  TickType_t proximo = xTaskGetTickCount() + periodo;

  for (;;) {
    // 1) Espera comandos até o próximo instante periódico (resposta imediata
    //    a comandos sem perder a periodicidade da malha).
    const TickType_t agora = xTaskGetTickCount();
    const TickType_t espera =
        (static_cast<int32_t>(proximo - agora) > 0) ? static_cast<TickType_t>(proximo - agora) : 0;
    Comando cmd;
    if (xQueueReceive(g_filaComandos, &cmd, espera) == pdTRUE) {
      processarComando(ctl, cmd);
      if (cmd.tipo == TipoComando::EMERGENCIA) {
        // Corta o aquecedor JÁ, sem esperar o próximo período.
        portENTER_CRITICAL(&g_mux);
        g_potencia = 0.0f;
        g_estado = Estado::FALHA;
        portEXIT_CRITICAL(&g_mux);
      }
      continue;
    }
    proximo += periodo;

    // 2) Última leitura do sensor (caixa postal). Leitura "velha" = inválida.
    LeituraSensor l;
    if (xQueuePeek(g_caixaSensor, &l, 0) == pdTRUE) leitura = l;
    const bool fresca = leitura.valida && (millis() - leitura.ms) < 2000;

    // 3) Passo da máquina de estados + malha de controle
    ctl.atualizar(millis(), leitura.temperatura, fresca, cestoFechado());
    const Saidas s = ctl.saidas();
    const Estado est = ctl.estado();

    portENTER_CRITICAL(&g_mux);
    g_potencia = s.potencia;
    g_ventoinha = s.ventoinha;
    g_estado = est;
    portEXIT_CRITICAL(&g_mux);
    pwmEscrever(PINO_VENTOINHA, VENTOINHA_CANAL, (s.ventoinha * ((1u << VENTOINHA_BITS) - 1)) / 100u);

    // 4) Eventos -> sinalização sonora e logs
    const uint8_t ev = ctl.consumirEventos();
    if (ev & EV_FALHA) pedirBipes(6, false);
    else if (ev & EV_CONCLUIDO) pedirBipes(3, true);
    else if (ev & EV_PREAQUECIDO) pedirBipes(2, false);
    else if (ev & EV_INICIO) pedirBipes(1, false);
#if SENSOR_TIPO == SENSOR_SIMULADO
    portENTER_CRITICAL(&g_mux);
    if (ev & EV_INICIO) g_inserirAlimento = true;
    if (est == Estado::OCIOSO && estadoAnterior != Estado::OCIOSO) g_removerAlimento = true;
    portEXIT_CRITICAL(&g_mux);
#endif
    if (est != estadoAnterior) {
      Serial.printf("[CTRL] %s -> %s (T=%.1f C, SP=%.1f C) %s\n", ControladorForno::nomeEstado(estadoAnterior),
                    ControladorForno::nomeEstado(est), leitura.temperatura, ctl.setpoint(),
                    ControladorForno::nomeFalha(ctl.falha()));
      estadoAnterior = est;
    }

    // 5) Publica a telemetria deste período e avisa a tarefa de comunicação
    const Telemetria tel = ctl.telemetria();
    xQueueOverwrite(g_caixaTelemetria, &tel);
    xTaskNotifyGive(g_hComunicacao);

    esp_task_wdt_reset();
  }
}

// -----------------------------------------------------------------------------
// Tarefa: comunicação UART2 <-> Raspberry Pi
// -----------------------------------------------------------------------------
static void tarefaComunicacao(void*) {
  Serial2.begin(UART_BAUD, SERIAL_8N1, PINO_UART_RX, PINO_UART_TX);
  char linha[TAMANHO_MAX_LINHA];
  size_t n = 0;
  bool descartando = false;
  uint32_t ultimoRx = 0;
  bool houveRx = false;
  uint32_t seq = 0;
  char tx[TAMANHO_MAX_LINHA];

  auto enviarTelemetria = [&]() {
    Telemetria t;
    if (xQueuePeek(g_caixaTelemetria, &t, 0) != pdTRUE) return;
    InfoEnlace e;
    e.link = houveRx && (millis() - ultimoRx) < TIMEOUT_LINK_MS;
    e.seq = ++seq;
    e.tMs = millis();
    const size_t k = formatarTelemetria(t, e, tx, sizeof(tx));
    if (k) Serial2.write(reinterpret_cast<const uint8_t*>(tx), k);
  };

  for (;;) {
    // ---- RX: monta linhas terminadas em '\n' ------------------------------
    while (Serial2.available() > 0) {
      const int c = Serial2.read();
      if (c < 0) break;
      if (c == '\r') continue;
      if (c != '\n') {
        if (n < sizeof(linha) - 1) linha[n++] = static_cast<char>(c);
        else descartando = true;  // linha longa demais
        continue;
      }
      linha[n] = '\0';
      const size_t tamanho = n;
      n = 0;
      if (descartando || tamanho == 0) {
        if (descartando) {
          const size_t k = formatarAck("?", Resultado::JSON_INVALIDO, tx, sizeof(tx));
          Serial2.write(reinterpret_cast<const uint8_t*>(tx), k);
        }
        descartando = false;
        continue;
      }
      houveRx = true;
      ultimoRx = millis();

      Comando cmd;
      if (!interpretarComando(linha, cmd)) {
        const size_t k = formatarAck("?", Resultado::JSON_INVALIDO, tx, sizeof(tx));
        Serial2.write(reinterpret_cast<const uint8_t*>(tx), k);
        continue;
      }
      if (cmd.tipo == TipoComando::PING || cmd.tipo == TipoComando::STATUS ||
          cmd.tipo == TipoComando::DESCONHECIDO) {
        // Tratados aqui mesmo: não precisam do controlador.
        const Resultado r =
            (cmd.tipo == TipoComando::DESCONHECIDO) ? Resultado::COMANDO_DESCONHECIDO : Resultado::OK;
        const size_t k = formatarAck(cmd.nome, r, tx, sizeof(tx));
        Serial2.write(reinterpret_cast<const uint8_t*>(tx), k);
        if (cmd.tipo == TipoComando::STATUS) enviarTelemetria();
        continue;
      }
      if (xQueueSend(g_filaComandos, &cmd, pdMS_TO_TICKS(10)) != pdTRUE) {
        const size_t k = formatarAck(cmd.nome, Resultado::FILA_CHEIA, tx, sizeof(tx));
        Serial2.write(reinterpret_cast<const uint8_t*>(tx), k);
      }
    }

    // ---- TX: respostas (ACK) geradas pela tarefa de controle ---------------
    Resposta r;
    while (xQueueReceive(g_filaRespostas, &r, 0) == pdTRUE) {
      const size_t k = formatarAck(r.nome, r.resultado, tx, sizeof(tx));
      Serial2.write(reinterpret_cast<const uint8_t*>(tx), k);
    }

    // ---- TX: telemetria (notificada pelo controle a cada 1 s) -------------
    // Bloqueia até 10 ms: libera a CPU e mantém a latência de RX baixa.
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10)) > 0) enviarTelemetria();
  }
}

// -----------------------------------------------------------------------------
// Tarefa: sinalização (LED de status + buzzer)
// -----------------------------------------------------------------------------
static void tarefaSinalizacao(void*) {
  pinMode(PINO_LED_STATUS, OUTPUT);
  pinMode(PINO_BUZZER, OUTPUT);
  uint32_t tick = 0;
  uint8_t bipesRestantes = 0;
  bool longo = false;
  uint32_t faseBipe = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(50));
    ++tick;
    Estado est;
    portENTER_CRITICAL(&g_mux);
    est = g_estado;
    if (g_bipes) {
      bipesRestantes = g_bipes;
      longo = g_bipeLongo;
      g_bipes = 0;
      faseBipe = 0;
    }
    portEXIT_CRITICAL(&g_mux);

    // Padrões do LED (tick = 50 ms)
    bool led = false;
    switch (est) {
      case Estado::OCIOSO: led = (tick % 40) < 2; break;        // pisca curto a cada 2 s
      case Estado::PREAQUECENDO: led = (tick % 6) < 3; break;   // ~3 Hz
      case Estado::COZINHANDO: led = true; break;               // aceso
      case Estado::PAUSADO: led = (tick % 20) < 2 || ((tick % 20) >= 4 && (tick % 20) < 6); break;
      case Estado::RESFRIANDO: led = (tick % 20) < 10; break;   // 1 Hz
      case Estado::FALHA: led = (tick % 2) == 0; break;         // 10 Hz
    }
    digitalWrite(PINO_LED_STATUS, led);

    // Bipes: curto = 150 ms on / 150 ms off; longo = 600 ms on / 200 ms off
    bool buzz = false;
    if (bipesRestantes) {
      const uint32_t on = longo ? 12 : 3, ciclo = longo ? 16 : 6;
      buzz = (faseBipe % ciclo) < on;
      if (++faseBipe % ciclo == 0) --bipesRestantes;
    }
    digitalWrite(PINO_BUZZER, buzz);
  }
}

// -----------------------------------------------------------------------------
// setup / loop (Arduino)
// -----------------------------------------------------------------------------
void setup() {
  // Saída de potência em estado seguro o mais cedo possível.
  pinMode(PINO_AQUECEDOR, OUTPUT);
  digitalWrite(PINO_AQUECEDOR, LOW);
  pinMode(PINO_CESTO, INPUT_PULLUP);
  pinMode(PINO_BOTAO_PARADA, INPUT_PULLUP);

  Serial.begin(115200);  // USB: logs de depuração
  delay(200);
  Serial.printf("\n=== Forno Inteligente SEL0337 — ESP32 (Arduino core %d) ===\n", ESP_ARDUINO_VERSION_MAJOR);

  g_caixaSensor = xQueueCreate(1, sizeof(LeituraSensor));
  g_caixaTelemetria = xQueueCreate(1, sizeof(Telemetria));
  g_filaComandos = xQueueCreate(8, sizeof(Comando));
  g_filaRespostas = xQueueCreate(8, sizeof(Resposta));

  g_cmdEmergencia.tipo = TipoComando::EMERGENCIA;
  strncpy(g_cmdEmergencia.nome, "EMERGENCIA", sizeof(g_cmdEmergencia.nome) - 1);

  wdtIniciar();

  xTaskCreatePinnedToCore(tarefaAquecedor, "aquecedor", 2048, nullptr, 5, nullptr, 1);
  xTaskCreatePinnedToCore(tarefaComunicacao, "comunicacao", 6144, nullptr, 2, &g_hComunicacao, 0);
  xTaskCreatePinnedToCore(tarefaControle, "controle", 6144, nullptr, 4, &g_hControle, 1);
  xTaskCreatePinnedToCore(tarefaSensor, "sensor", 4096, nullptr, 3, nullptr, 1);
  xTaskCreatePinnedToCore(tarefaSinalizacao, "sinalizacao", 2048, nullptr, 1, nullptr, 0);

  attachInterrupt(digitalPinToInterrupt(PINO_BOTAO_PARADA), isrBotaoParada, FALLING);
}

void loop() {
  // Todo o trabalho está nas tarefas; a loopTask apenas dorme.
  vTaskDelay(pdMS_TO_TICKS(1000));
}
