// controlador.cpp — máquina de estados e malha de controle (ver controlador.h)
#include "controlador.h"

namespace forno {

ConfigForno::ConfigForno()
    : tempMin(40.0f),
      tempMax(230.0f),
      tempCorte(250.0f),
      tempoMinMin(1),
      tempoMaxMin(60),
      faixaPreaquecimento(5.0f),
      ventoinhaCozimento(80),
      ventoinhaPreaquecimento(100),
      ventoinhaResfriamento(100),
      ventoinhaPausa(0),
      tempResfriado(60.0f),
      resfriamentoMinMs(15000),
      resfriamentoMaxMs(120000),
      modo(ModoControle::PID),
      pid(),
      histerese(2.0f),
      runawayPotenciaMin(90.0f),
      runawayJanelaMs(120000),
      runawayElevacaoMin(2.0f),
      falhasSensorMax(3) {}

ControladorForno::ControladorForno(const ConfigForno& cfg)
    : cfg_(cfg),
      estado_(Estado::OCIOSO),
      estadoAntesPausa_(Estado::OCIOSO),
      pausaPorComando_(false),
      falha_(Falha::NENHUMA),
      setpoint_(0.0f),
      tempoTotalMs_(0),
      tempoRestanteMs_(0),
      temperatura_(25.0f),
      temperaturaConhecida_(false),
      falhasSensor_(0),
      cestoFechado_(true),
      ligadoOnOff_(false),
      ventilacaoResidual_(false),
      agoraMs_(0),
      ultimoPassoMs_(0),
      primeiroPasso_(true),
      inicioEstadoMs_(0),
      runawayAtivo_(false),
      runawayInicioMs_(0),
      runawayTempInicio_(0.0f),
      eventos_(0) {
  saidas_.potencia = 0.0f;
  saidas_.ventoinha = 0;
  pid_.configurar(cfg_.pid);
}

// -----------------------------------------------------------------------------
// Comandos
// -----------------------------------------------------------------------------
Resultado ControladorForno::iniciar(uint16_t tempoMin, float tempAlvo) {
  if (estado_ == Estado::FALHA) return Resultado::EM_FALHA;
  if (estado_ != Estado::OCIOSO && estado_ != Estado::RESFRIANDO) return Resultado::ESTADO_INVALIDO;
  if (!(tempAlvo >= cfg_.tempMin && tempAlvo <= cfg_.tempMax)) return Resultado::TEMP_FORA_FAIXA;
  if (tempoMin < cfg_.tempoMinMin || tempoMin > cfg_.tempoMaxMin) return Resultado::TEMPO_FORA_FAIXA;
  if (!cestoFechado_) return Resultado::CESTO_ABERTO;

  setpoint_ = tempAlvo;
  tempoTotalMs_ = static_cast<uint32_t>(tempoMin) * 60000u;
  tempoRestanteMs_ = static_cast<int32_t>(tempoTotalMs_);
  pid_.reiniciar(temperatura_);
  ligadoOnOff_ = false;
  runawayAtivo_ = false;
  eventos_ |= EV_INICIO;

  // Se o forno já está quente (ex.: ciclo emendado), pula o preaquecimento.
  if (temperaturaConhecida_ && temperatura_ >= setpoint_ - cfg_.faixaPreaquecimento) {
    entrarEstado(Estado::COZINHANDO);
  } else {
    entrarEstado(Estado::PREAQUECENDO);
  }
  return Resultado::OK;
}

Resultado ControladorForno::parar() {
  switch (estado_) {
    case Estado::PREAQUECENDO:
    case Estado::COZINHANDO:
    case Estado::PAUSADO:
      eventos_ |= EV_PARADO;
      entrarEstado(Estado::RESFRIANDO);
      return Resultado::OK;
    case Estado::OCIOSO:
    case Estado::RESFRIANDO:
    case Estado::FALHA:
      return Resultado::OK;  // idempotente: parar algo parado não é erro
  }
  return Resultado::OK;
}

Resultado ControladorForno::pausar() {
  if (estado_ != Estado::PREAQUECENDO && estado_ != Estado::COZINHANDO) return Resultado::ESTADO_INVALIDO;
  estadoAntesPausa_ = estado_;
  pausaPorComando_ = true;
  eventos_ |= EV_PAUSA;
  entrarEstado(Estado::PAUSADO);
  return Resultado::OK;
}

Resultado ControladorForno::retomar() {
  if (estado_ != Estado::PAUSADO) return Resultado::ESTADO_INVALIDO;
  if (!cestoFechado_) return Resultado::CESTO_ABERTO;
  pausaPorComando_ = false;
  pid_.retomar(temperatura_);
  runawayAtivo_ = false;
  eventos_ |= EV_RETOMADA;
  entrarEstado(estadoAntesPausa_);
  return Resultado::OK;
}

Resultado ControladorForno::ajustar(float tempAlvo, int32_t tempoMin) {
  if (estado_ != Estado::PREAQUECENDO && estado_ != Estado::COZINHANDO && estado_ != Estado::PAUSADO) {
    return Resultado::ESTADO_INVALIDO;
  }
  if (!(tempAlvo >= cfg_.tempMin && tempAlvo <= cfg_.tempMax)) return Resultado::TEMP_FORA_FAIXA;
  if (tempoMin >= 0) {
    if (tempoMin < cfg_.tempoMinMin || tempoMin > cfg_.tempoMaxMin) return Resultado::TEMPO_FORA_FAIXA;
    tempoTotalMs_ = static_cast<uint32_t>(tempoMin) * 60000u;
    tempoRestanteMs_ = static_cast<int32_t>(tempoTotalMs_);
  }
  setpoint_ = tempAlvo;
  return Resultado::OK;
}

Resultado ControladorForno::resetarFalha() {
  if (estado_ != Estado::FALHA) return Resultado::OK;
  // Só libera se a causa desapareceu: sensor respondendo e temperatura segura.
  if (falhasSensor_ > 0 || !temperaturaConhecida_) return Resultado::EM_FALHA;
  if (temperatura_ >= cfg_.tempCorte - 20.0f) return Resultado::EM_FALHA;
  falha_ = Falha::NENHUMA;
  entrarEstado(Estado::OCIOSO);
  return Resultado::OK;
}

Resultado ControladorForno::paradaEmergencia() {
  entrarFalha(Falha::PARADA_EMERGENCIA);
  return Resultado::OK;
}

Resultado ControladorForno::configurarModo(ModoControle modo) {
  cfg_.modo = modo;
  pid_.retomar(temperatura_);
  ligadoOnOff_ = false;
  return Resultado::OK;
}

Resultado ControladorForno::configurarPid(float kp, float ki, float kd) {
  if (kp < 0.0f || ki < 0.0f || kd < 0.0f || kp > 1000.0f || ki > 100.0f || kd > 10000.0f) {
    return Resultado::PARAMETRO_INVALIDO;
  }
  cfg_.pid.kp = kp;
  cfg_.pid.ki = ki;
  cfg_.pid.kd = kd;
  pid_.configurar(cfg_.pid);
  return Resultado::OK;
}

Resultado ControladorForno::configurarHisterese(float h) {
  if (!(h > 0.0f && h <= 20.0f)) return Resultado::PARAMETRO_INVALIDO;
  cfg_.histerese = h;
  return Resultado::OK;
}

Resultado ControladorForno::configurarVentoinha(uint8_t pct) {
  if (pct > 100) return Resultado::PARAMETRO_INVALIDO;
  cfg_.ventoinhaCozimento = pct;
  return Resultado::OK;
}

// -----------------------------------------------------------------------------
// Passo periódico
// -----------------------------------------------------------------------------
void ControladorForno::atualizar(uint32_t agoraMs, float temperatura, bool leituraValida,
                                 bool cestoFechado) {
  float dt = 1.0f;
  if (!primeiroPasso_) {
    dt = static_cast<float>(agoraMs - ultimoPassoMs_) / 1000.0f;  // aritmética modular: ok no "wrap"
    if (dt <= 0.0f || dt > 10.0f) dt = 1.0f;
  }
  primeiroPasso_ = false;
  ultimoPassoMs_ = agoraMs;
  agoraMs_ = agoraMs;
  cestoFechado_ = cestoFechado;

  // 1) Validação do sensor ----------------------------------------------------
  if (leituraValida) {
    falhasSensor_ = 0;
    temperatura_ = temperatura;
    temperaturaConhecida_ = true;
  } else if (falhasSensor_ < 255) {
    ++falhasSensor_;
  }
  if (falhasSensor_ >= cfg_.falhasSensorMax && estado_ != Estado::FALHA) {
    entrarFalha(Falha::SENSOR);
  }

  // 2) Sobretemperatura (vale em qualquer estado) ----------------------------
  if (leituraValida && temperatura >= cfg_.tempCorte && estado_ != Estado::FALHA) {
    entrarFalha(Falha::SOBRETEMPERATURA);
  }

  // 3) Máquina de estados ----------------------------------------------------
  // Pausa causada pelo cesto: retoma sozinho quando o cesto volta, e o estado
  // retomado já calcula as saídas neste mesmo passo.
  if (estado_ == Estado::PAUSADO && !pausaPorComando_ && cestoFechado_) {
    pid_.retomar(temperatura_);
    runawayAtivo_ = false;
    eventos_ |= EV_RETOMADA;
    entrarEstado(estadoAntesPausa_);
  }

  float potencia = 0.0f;
  uint8_t ventoinha = 0;

  switch (estado_) {
    case Estado::OCIOSO:
      // Calor residual (ex.: resfriamento encerrado pelo tempo máximo, ou falha
      // resetada): continua ventilando até esfriar, com histerese de 10 °C.
      ventoinha = ventilacaoResidual() ? cfg_.ventoinhaResfriamento : 0;
      break;

    case Estado::PREAQUECENDO:
      if (!cestoFechado_) {
        estadoAntesPausa_ = estado_;
        pausaPorComando_ = false;
        eventos_ |= EV_PAUSA;
        entrarEstado(Estado::PAUSADO);
        ventoinha = cfg_.ventoinhaPausa;
        break;
      }
      potencia = calcularPotencia(dt);
      ventoinha = cfg_.ventoinhaPreaquecimento;
      if (temperatura_ >= setpoint_ - cfg_.faixaPreaquecimento) {
        eventos_ |= EV_PREAQUECIDO;
        entrarEstado(Estado::COZINHANDO);
      }
      break;

    case Estado::COZINHANDO:
      if (!cestoFechado_) {
        estadoAntesPausa_ = estado_;
        pausaPorComando_ = false;
        eventos_ |= EV_PAUSA;
        entrarEstado(Estado::PAUSADO);
        ventoinha = cfg_.ventoinhaPausa;
        break;
      }
      potencia = calcularPotencia(dt);
      ventoinha = cfg_.ventoinhaCozimento;
      tempoRestanteMs_ -= static_cast<int32_t>(dt * 1000.0f + 0.5f);
      if (tempoRestanteMs_ <= 0) {
        tempoRestanteMs_ = 0;
        potencia = 0.0f;
        eventos_ |= EV_CONCLUIDO;
        entrarEstado(Estado::RESFRIANDO);
        ventoinha = cfg_.ventoinhaResfriamento;
      }
      break;

    case Estado::PAUSADO:
      ventoinha = cfg_.ventoinhaPausa;  // aquecedor desligado, tempo congelado
      break;

    case Estado::RESFRIANDO: {
      ventoinha = cfg_.ventoinhaResfriamento;
      const uint32_t noEstado = agoraMs_ - inicioEstadoMs_;
      const bool frio = temperaturaConhecida_ && temperatura_ <= cfg_.tempResfriado;
      if (noEstado >= cfg_.resfriamentoMinMs && (frio || noEstado >= cfg_.resfriamentoMaxMs)) {
        entrarEstado(Estado::OCIOSO);
        ventilacaoResidual_ = !frio;  // ainda quente: mantém a ventoinha em OCIOSO
        ventoinha = ventilacaoResidual() ? cfg_.ventoinhaResfriamento : 0;
      }
      break;
    }

    case Estado::FALHA:
      // Aquecedor SEMPRE desligado; ventoinha ligada enquanto houver calor
      // (exceto falha de sensor: sem leitura confiável, ventila por segurança).
      ventoinha = (falha_ == Falha::SENSOR || temperatura_ > cfg_.tempResfriado)
                      ? cfg_.ventoinhaResfriamento
                      : 0;
      potencia = 0.0f;
      break;
  }

  if (estado_ == Estado::PREAQUECENDO || estado_ == Estado::COZINHANDO) {
    verificarRunaway(potencia);
  } else {
    runawayAtivo_ = false;
  }
  if (estado_ == Estado::FALHA) potencia = 0.0f;  // redundância proposital

  saidas_.potencia = potencia;
  saidas_.ventoinha = ventoinha;
}

bool ControladorForno::ventilacaoResidual() {
  if (!temperaturaConhecida_) return false;
  if (temperatura_ > cfg_.tempResfriado + 10.0f) ventilacaoResidual_ = true;
  if (temperatura_ <= cfg_.tempResfriado) ventilacaoResidual_ = false;
  return ventilacaoResidual_;
}

float ControladorForno::calcularPotencia(float dt) {
  if (cfg_.modo == ModoControle::PID) {
    return pid_.calcular(setpoint_, temperatura_, dt);
  }
  // Liga-desliga com histerese: liga abaixo de (SP - h), desliga ao atingir SP.
  if (temperatura_ <= setpoint_ - cfg_.histerese) ligadoOnOff_ = true;
  if (temperatura_ >= setpoint_) ligadoOnOff_ = false;
  return ligadoOnOff_ ? 100.0f : 0.0f;
}

void ControladorForno::verificarRunaway(float potencia) {
  if (potencia < cfg_.runawayPotenciaMin) {
    runawayAtivo_ = false;
    return;
  }
  if (!runawayAtivo_) {
    runawayAtivo_ = true;
    runawayInicioMs_ = agoraMs_;
    runawayTempInicio_ = temperatura_;
    return;
  }
  if (agoraMs_ - runawayInicioMs_ >= cfg_.runawayJanelaMs) {
    if (temperatura_ - runawayTempInicio_ < cfg_.runawayElevacaoMin) {
      entrarFalha(Falha::AQUECIMENTO_INEFICAZ);
    } else {
      runawayInicioMs_ = agoraMs_;  // nova janela
      runawayTempInicio_ = temperatura_;
    }
  }
}

void ControladorForno::entrarEstado(Estado novo) {
  estado_ = novo;
  inicioEstadoMs_ = agoraMs_;
}

void ControladorForno::entrarFalha(Falha f) {
  falha_ = f;
  saidas_.potencia = 0.0f;
  eventos_ |= EV_FALHA;
  entrarEstado(Estado::FALHA);
}

uint8_t ControladorForno::consumirEventos() {
  const uint8_t e = eventos_;
  eventos_ = 0;
  return e;
}

Telemetria ControladorForno::telemetria() const {
  Telemetria t;
  t.temperatura = temperatura_;
  t.setpoint = (estado_ == Estado::OCIOSO) ? 0.0f : setpoint_;
  t.potencia = saidas_.potencia;
  t.aquecedor = saidas_.potencia > 0.0f;
  t.ventoinha = saidas_.ventoinha;
  t.estado = estado_;
  t.tempoRestanteS = static_cast<uint32_t>((tempoRestanteMs_ > 0 ? tempoRestanteMs_ : 0) + 999) / 1000u;
  t.tempoTotalS = tempoTotalMs_ / 1000u;
  t.cestoFechado = cestoFechado_;
  t.falha = falha_;
  t.modo = cfg_.modo;
  return t;
}

// -----------------------------------------------------------------------------
// Nomes (usados no protocolo JSON e nos logs)
// -----------------------------------------------------------------------------
const char* ControladorForno::nomeEstado(Estado e) {
  switch (e) {
    case Estado::OCIOSO: return "OCIOSO";
    case Estado::PREAQUECENDO: return "PREAQUECENDO";
    case Estado::COZINHANDO: return "COZINHANDO";
    case Estado::PAUSADO: return "PAUSADO";
    case Estado::RESFRIANDO: return "RESFRIANDO";
    case Estado::FALHA: return "FALHA";
  }
  return "?";
}

const char* ControladorForno::nomeFalha(Falha f) {
  switch (f) {
    case Falha::NENHUMA: return "";
    case Falha::SOBRETEMPERATURA: return "SOBRETEMPERATURA";
    case Falha::SENSOR: return "SENSOR";
    case Falha::AQUECIMENTO_INEFICAZ: return "AQUECIMENTO_INEFICAZ";
    case Falha::PARADA_EMERGENCIA: return "PARADA_EMERGENCIA";
  }
  return "?";
}

const char* ControladorForno::nomeResultado(Resultado r) {
  switch (r) {
    case Resultado::OK: return "ok";
    case Resultado::TEMP_FORA_FAIXA: return "temp_fora_da_faixa";
    case Resultado::TEMPO_FORA_FAIXA: return "tempo_fora_da_faixa";
    case Resultado::ESTADO_INVALIDO: return "estado_invalido";
    case Resultado::EM_FALHA: return "em_falha";
    case Resultado::CESTO_ABERTO: return "cesto_aberto";
    case Resultado::PARAMETRO_INVALIDO: return "parametro_invalido";
    case Resultado::COMANDO_DESCONHECIDO: return "comando_desconhecido";
    case Resultado::JSON_INVALIDO: return "json_invalido";
    case Resultado::FILA_CHEIA: return "fila_cheia";
  }
  return "?";
}

const char* ControladorForno::nomeModo(ModoControle m) {
  return m == ModoControle::PID ? "PID" : "LIGA_DESLIGA";
}

}  // namespace forno
