// =============================================================================
//  protocolo.h — Protocolo UART ESP32 <-> Raspberry Pi (JSON, 1 mensagem/linha)
// -----------------------------------------------------------------------------
//  Camada física : UART 3,3 V, 115200 bps, 8N1, sem controle de fluxo.
//  Enquadramento : cada mensagem é UM objeto JSON terminado por '\n'
//                  ("JSON Lines"). '\r' é ignorado. Linhas > 255 bytes são
//                  descartadas.
//
//  ESP32 -> RPi (telemetria, 1 Hz):
//   {"temp_atual":185.5,"setpoint":200.0,"status_heater":1,"fan_speed":80,
//    "estado":"COZINHANDO","potencia":63.2,"tempo_restante_s":512,
//    "tempo_total_s":900,"cesto":1,"falha":"","modo":"PID","link":1,
//    "seq":1234,"t_ms":456789}
//
//  RPi -> ESP32 (comandos):
//   {"comando":"START","tempo_min":15,"temp_target":200}
//   {"comando":"STOP"} | {"comando":"PAUSE"} | {"comando":"RESUME"}
//   {"comando":"SET","temp_target":190[,"tempo_min":10]}
//   {"comando":"RESET"} | {"comando":"PING"} | {"comando":"STATUS"}
//   {"comando":"CONFIG","modo":"PID"|"LIGA_DESLIGA","kp":4,"ki":0.04,
//    "kd":20,"histerese":2,"ventoinha":80}       (todos opcionais)
//
//  ESP32 -> RPi (confirmação de TODO comando):
//   {"ack":"START","ok":true}
//   {"ack":"START","ok":false,"erro":"temp_fora_da_faixa"}
// =============================================================================
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "controlador.h"

namespace forno {

static const size_t TAMANHO_MAX_LINHA = 256;

enum class TipoComando : uint8_t {
  START = 0,
  STOP,
  PAUSE,
  RESUME,
  SET,
  RESET,
  PING,
  STATUS,
  CONFIG,
  EMERGENCIA,    // gerado SOMENTE localmente (botão físico); não existe no texto JSON
  DESCONHECIDO,  // JSON válido, mas "comando" não reconhecido
  INVALIDO       // JSON malformado ou sem o campo "comando"
};

struct Comando {
  TipoComando tipo;
  char nome[16];  // texto original do campo "comando" (ecoado no ack)

  bool temTempo;
  int32_t tempoMin;
  bool temTemp;
  float tempAlvo;

  // CONFIG
  bool temModo;
  ModoControle modo;
  bool temKp, temKi, temKd;
  float kp, ki, kd;
  bool temHisterese;
  float histerese;
  bool temVentoinha;
  int32_t ventoinha;

  Comando();
};

struct InfoEnlace {
  bool link;      // RPi ativo (recebeu algo nos últimos TIMEOUT_LINK_MS)
  uint32_t seq;   // contador de telemetria (detecção de perdas na RPi)
  uint32_t tMs;   // tempo do ESP32 (ms desde o boot)
};

// Interpreta uma linha (sem o '\n'). Retorna false se o JSON for inválido.
bool interpretarComando(const char* linha, Comando& cmd);

// Executa um comando de controle no controlador e devolve o resultado.
// (PING e STATUS são tratados pela camada de comunicação; aqui retornam OK.)
Resultado executarComando(ControladorForno& ctl, const Comando& cmd);

// Serializa mensagens. Retornam o número de bytes escritos (sem o '\0'),
// já incluindo o '\n' final. Retornam 0 se o buffer for pequeno.
size_t formatarTelemetria(const Telemetria& t, const InfoEnlace& e, char* buf, size_t tam);
size_t formatarAck(const char* nomeComando, Resultado r, char* buf, size_t tam);

}  // namespace forno
