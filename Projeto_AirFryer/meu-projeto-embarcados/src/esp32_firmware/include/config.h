// =============================================================================
//  config.h — Pinagem e parâmetros do firmware (ESP32 DevKit V1, 30/38 pinos)
//  Ver docs/esquematico.pdf para a fiação completa.
// =============================================================================
#pragma once

// ---------------- Seleção do sensor de temperatura ---------------------------
#define SENSOR_DS18B20 1   // 1-Wire, -55..+125 °C  -> protótipo de bancada (até ~110 °C)
#define SENSOR_MAX6675 2   // termopar tipo K via SPI, 0..1023 °C -> faixa real de air fryer
#define SENSOR_SIMULADO 3  // "sensor virtual": modelo térmico roda no próprio ESP32

#ifndef SENSOR_TIPO
#define SENSOR_TIPO SENSOR_DS18B20
#endif

// ---------------- Pinos ------------------------------------------------------
#define PINO_DS18B20        4    // dados 1-Wire (pull-up 4,7 kΩ para 3V3)
#define PINO_MAX6675_SCK    18
#define PINO_MAX6675_SO     19
#define PINO_MAX6675_CS     5
#define PINO_AQUECEDOR      26   // entrada do SSR / driver do relé (ativo em nível alto)
#define PINO_VENTOINHA      25   // PWM 25 kHz -> gate do MOSFET da ventoinha 12 V
#define PINO_BUZZER         27   // buzzer ativo via transistor NPN
#define PINO_LED_STATUS     2    // LED azul da placa DevKit
#define PINO_BOTAO_PARADA   33   // botão de parada de emergência (NA, para GND)
#define PINO_CESTO          32   // chave do cesto (fechada = GND = cesto no lugar)
#define PINO_UART_RX        16   // UART2 RX  <- TX da Raspberry Pi (GPIO14, pino 8)
#define PINO_UART_TX        17   // UART2 TX  -> RX da Raspberry Pi (GPIO15, pino 10)

// Se 0, ignora a chave do cesto (útil em bancada sem a chave instalada).
#ifndef USAR_CHAVE_CESTO
#define USAR_CHAVE_CESTO 1
#endif

// ---------------- Comunicação ------------------------------------------------
#define UART_BAUD           115200
#define TIMEOUT_LINK_MS     5000    // sem receber nada da RPi -> link = 0

// ---------------- Temporização (tarefas FreeRTOS) ----------------------------
#define PERIODO_CONTROLE_MS     1000  // malha de controle + telemetria (1 Hz)
#define PERIODO_SENSOR_MS       500   // aquisição de temperatura (2 Hz)
#define PERIODO_AQUECEDOR_MS    20    // resolução da saída proporcional no tempo
#define JANELA_AQUECEDOR_MS     2000  // janela do "PWM lento" do SSR (zero-cross)
#define TIMEOUT_WDT_S           5     // Task Watchdog

// ---------------- PWM da ventoinha (LEDC) -------------------------------------
#define VENTOINHA_CANAL     0
#define VENTOINHA_FREQ_HZ   25000
#define VENTOINHA_BITS      10

// ---------------- Faixas de operação por sensor -------------------------------
#if SENSOR_TIPO == SENSOR_DS18B20
  // DS18B20: limite do componente = +125 °C. Mantemos margem de segurança.
  #define TEMP_SETPOINT_MAX   110.0f
  #define TEMP_CORTE          120.0f
  #define TEMP_RESFRIADO      45.0f
#else
  #define TEMP_SETPOINT_MAX   230.0f
  #define TEMP_CORTE          250.0f
  #define TEMP_RESFRIADO      60.0f
#endif
#define TEMP_SETPOINT_MIN   40.0f

// Rejeição de leituras implausíveis (ex.: ruído no barramento 1-Wire):
// variação maior que isto entre duas amostras (500 ms) é descartada.
#define SALTO_MAXIMO_C      15.0f
