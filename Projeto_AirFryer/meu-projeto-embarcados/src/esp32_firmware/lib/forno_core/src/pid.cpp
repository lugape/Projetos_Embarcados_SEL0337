// pid.cpp — implementação do PID discreto (ver pid.h)
#include "pid.h"

namespace forno {

Pid::Pid()
    : integral_(0.0f),
      medidaAnterior_(0.0f),
      derivadaFiltrada_(0.0f),
      primeiro_(true),
      ultP_(0.0f),
      ultD_(0.0f) {}

void Pid::configurar(const ParametrosPid& p) {
  p_ = p;
  // Ao mudar limites, garante que o integrador continue dentro deles.
  integral_ = limitar(integral_, p_.saidaMin, p_.saidaMax);
}

void Pid::reiniciar(float medidaAtual) {
  integral_ = 0.0f;
  retomar(medidaAtual);
}

void Pid::retomar(float medidaAtual) {
  medidaAnterior_ = medidaAtual;
  derivadaFiltrada_ = 0.0f;
  primeiro_ = false;
  ultP_ = 0.0f;
  ultD_ = 0.0f;
}

float Pid::calcular(float setpoint, float medida, float dt) {
  if (dt <= 0.0f) dt = 1e-3f;

  const float erro = setpoint - medida;

  // ---- Proporcional -------------------------------------------------------
  const float P = p_.kp * erro;

  // ---- Derivativo sobre a medição, com filtro de 1ª ordem ------------------
  if (primeiro_) {
    medidaAnterior_ = medida;
    derivadaFiltrada_ = 0.0f;
    primeiro_ = false;
  }
  const float derivadaBruta = (medida - medidaAnterior_) / dt;
  const float alfa = dt / (p_.tauD + dt);
  derivadaFiltrada_ += alfa * (derivadaBruta - derivadaFiltrada_);
  medidaAnterior_ = medida;
  const float D = -p_.kd * derivadaFiltrada_;

  // ---- Integral com anti-windup (integração condicional) ------------------
  const float integralCandidata = integral_ + p_.ki * erro * dt;
  const float uCandidata = P + integralCandidata + D;
  const bool saturaAlto = (uCandidata > p_.saidaMax) && (erro > 0.0f);
  const bool saturaBaixo = (uCandidata < p_.saidaMin) && (erro < 0.0f);
  if (!saturaAlto && !saturaBaixo) {
    integral_ = integralCandidata;
  }
  integral_ = limitar(integral_, p_.saidaMin, p_.saidaMax);

  ultP_ = P;
  ultD_ = D;
  return limitar(P + integral_ + D, p_.saidaMin, p_.saidaMax);
}

}  // namespace forno
