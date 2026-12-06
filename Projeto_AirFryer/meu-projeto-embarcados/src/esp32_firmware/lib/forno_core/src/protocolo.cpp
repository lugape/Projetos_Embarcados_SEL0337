// protocolo.cpp — codificação/decodificação JSON (ArduinoJson v7)
#include "protocolo.h"

#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

namespace forno {

Comando::Comando()
    : tipo(TipoComando::INVALIDO),
      temTempo(false),
      tempoMin(0),
      temTemp(false),
      tempAlvo(0.0f),
      temModo(false),
      modo(ModoControle::PID),
      temKp(false),
      temKi(false),
      temKd(false),
      kp(0.0f),
      ki(0.0f),
      kd(0.0f),
      temHisterese(false),
      histerese(0.0f),
      temVentoinha(false),
      ventoinha(0) {
  strcpy(nome, "?");
}

static TipoComando tipoDe(const char* s) {
  struct Par {
    const char* nome;
    TipoComando tipo;
  };
  static const Par tabela[] = {
      {"START", TipoComando::START},   {"STOP", TipoComando::STOP},
      {"PAUSE", TipoComando::PAUSE},   {"RESUME", TipoComando::RESUME},
      {"SET", TipoComando::SET},       {"RESET", TipoComando::RESET},
      {"PING", TipoComando::PING},     {"STATUS", TipoComando::STATUS},
      {"CONFIG", TipoComando::CONFIG},
  };
  for (size_t i = 0; i < sizeof(tabela) / sizeof(tabela[0]); ++i) {
    if (strcmp(s, tabela[i].nome) == 0) return tabela[i].tipo;
  }
  return TipoComando::DESCONHECIDO;
}

// Aceita número inteiro ou real.
static bool lerNumero(JsonVariantConst v, float& saida) {
  if (v.is<float>() || v.is<int>() || v.is<long>()) {
    saida = v.as<float>();
    return isfinite(saida);
  }
  return false;
}

bool interpretarComando(const char* linha, Comando& cmd) {
  cmd = Comando();
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, linha);
  if (err || !doc.is<JsonObject>()) {
    cmd.tipo = TipoComando::INVALIDO;
    return false;
  }
  const char* nome = doc["comando"];
  if (nome == nullptr) {
    cmd.tipo = TipoComando::INVALIDO;
    return false;
  }
  strncpy(cmd.nome, nome, sizeof(cmd.nome) - 1);
  cmd.nome[sizeof(cmd.nome) - 1] = '\0';
  cmd.tipo = tipoDe(nome);

  float x;
  if (lerNumero(doc["tempo_min"], x)) {
    cmd.temTempo = true;
    cmd.tempoMin = static_cast<int32_t>(lroundf(x));
  }
  if (lerNumero(doc["temp_target"], x)) {
    cmd.temTemp = true;
    cmd.tempAlvo = x;
  }
  const char* modo = doc["modo"];
  if (modo != nullptr) {
    if (strcmp(modo, "PID") == 0) {
      cmd.temModo = true;
      cmd.modo = ModoControle::PID;
    } else if (strcmp(modo, "LIGA_DESLIGA") == 0 || strcmp(modo, "BANG_BANG") == 0) {
      cmd.temModo = true;
      cmd.modo = ModoControle::LIGA_DESLIGA;
    }
  }
  if (lerNumero(doc["kp"], x)) { cmd.temKp = true; cmd.kp = x; }
  if (lerNumero(doc["ki"], x)) { cmd.temKi = true; cmd.ki = x; }
  if (lerNumero(doc["kd"], x)) { cmd.temKd = true; cmd.kd = x; }
  if (lerNumero(doc["histerese"], x)) { cmd.temHisterese = true; cmd.histerese = x; }
  if (lerNumero(doc["ventoinha"], x)) {
    cmd.temVentoinha = true;
    cmd.ventoinha = static_cast<int32_t>(lroundf(x));
  }
  return true;
}

Resultado executarComando(ControladorForno& ctl, const Comando& cmd) {
  switch (cmd.tipo) {
    case TipoComando::START:
      if (!cmd.temTempo || !cmd.temTemp) return Resultado::PARAMETRO_INVALIDO;
      if (cmd.tempoMin < 0 || cmd.tempoMin > 0xFFFF) return Resultado::TEMPO_FORA_FAIXA;
      return ctl.iniciar(static_cast<uint16_t>(cmd.tempoMin), cmd.tempAlvo);
    case TipoComando::STOP:
      return ctl.parar();
    case TipoComando::PAUSE:
      return ctl.pausar();
    case TipoComando::RESUME:
      return ctl.retomar();
    case TipoComando::SET:
      if (!cmd.temTemp) return Resultado::PARAMETRO_INVALIDO;
      return ctl.ajustar(cmd.tempAlvo, cmd.temTempo ? cmd.tempoMin : -1);
    case TipoComando::RESET:
      return ctl.resetarFalha();
    case TipoComando::CONFIG: {
      // Valida tudo antes de aplicar (tudo ou nada).
      const ParametrosPid& atual = ctl.config().pid;
      const float kp = cmd.temKp ? cmd.kp : atual.kp;
      const float ki = cmd.temKi ? cmd.ki : atual.ki;
      const float kd = cmd.temKd ? cmd.kd : atual.kd;
      if (kp < 0 || ki < 0 || kd < 0) return Resultado::PARAMETRO_INVALIDO;
      if (cmd.temHisterese && !(cmd.histerese > 0.0f && cmd.histerese <= 20.0f)) {
        return Resultado::PARAMETRO_INVALIDO;
      }
      if (cmd.temVentoinha && (cmd.ventoinha < 0 || cmd.ventoinha > 100)) {
        return Resultado::PARAMETRO_INVALIDO;
      }
      Resultado r = Resultado::OK;
      if (cmd.temKp || cmd.temKi || cmd.temKd) r = ctl.configurarPid(kp, ki, kd);
      if (r != Resultado::OK) return r;
      if (cmd.temHisterese) ctl.configurarHisterese(cmd.histerese);
      if (cmd.temVentoinha) ctl.configurarVentoinha(static_cast<uint8_t>(cmd.ventoinha));
      if (cmd.temModo) ctl.configurarModo(cmd.modo);
      return Resultado::OK;
    }
    case TipoComando::EMERGENCIA:
      return ctl.paradaEmergencia();
    case TipoComando::PING:
    case TipoComando::STATUS:
      return Resultado::OK;
    case TipoComando::DESCONHECIDO:
      return Resultado::COMANDO_DESCONHECIDO;
    case TipoComando::INVALIDO:
      return Resultado::JSON_INVALIDO;
  }
  return Resultado::COMANDO_DESCONHECIDO;
}

static float umaCasa(float x) { return roundf(x * 10.0f) / 10.0f; }

static size_t finalizarLinha(JsonDocument& doc, char* buf, size_t tam) {
  const size_t n = measureJson(doc);
  if (n + 2 > tam) return 0;  // espaço para '\n' e '\0'
  serializeJson(doc, buf, tam);
  buf[n] = '\n';
  buf[n + 1] = '\0';
  return n + 1;
}

size_t formatarTelemetria(const Telemetria& t, const InfoEnlace& e, char* buf, size_t tam) {
  JsonDocument doc;
  // Campos exigidos no roteiro (mesmos nomes do exemplo):
  doc["temp_atual"] = umaCasa(t.temperatura);
  doc["setpoint"] = umaCasa(t.setpoint);
  doc["status_heater"] = t.aquecedor ? 1 : 0;
  doc["fan_speed"] = t.ventoinha;
  // Campos adicionais:
  doc["estado"] = ControladorForno::nomeEstado(t.estado);
  doc["potencia"] = umaCasa(t.potencia);
  doc["tempo_restante_s"] = t.tempoRestanteS;
  doc["tempo_total_s"] = t.tempoTotalS;
  doc["cesto"] = t.cestoFechado ? 1 : 0;
  doc["falha"] = ControladorForno::nomeFalha(t.falha);
  doc["modo"] = ControladorForno::nomeModo(t.modo);
  doc["link"] = e.link ? 1 : 0;
  doc["seq"] = e.seq;
  doc["t_ms"] = e.tMs;
  return finalizarLinha(doc, buf, tam);
}

size_t formatarAck(const char* nomeComando, Resultado r, char* buf, size_t tam) {
  JsonDocument doc;
  doc["ack"] = nomeComando;
  doc["ok"] = (r == Resultado::OK);
  if (r != Resultado::OK) doc["erro"] = ControladorForno::nomeResultado(r);
  return finalizarLinha(doc, buf, tam);
}

}  // namespace forno
