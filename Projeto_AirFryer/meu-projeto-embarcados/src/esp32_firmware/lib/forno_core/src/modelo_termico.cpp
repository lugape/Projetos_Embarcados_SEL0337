// modelo_termico.cpp — integração explícita (Euler) do modelo de 4ª ordem
#include "modelo_termico.h"

#include <math.h>

namespace forno {

ParametrosModelo::ParametrosModelo()
    : potenciaW(1700.0f),
      tAmb(25.0f),
      cAquecedor(150.0f),
      cAr(700.0f),
      gAqAr0(25.0f),
      gPerda0(5.0f),
      gPerdaCestoAberto(20.0f),
      tauSensor(6.0f),
      cAlimento(1700.0f),
      gArAlimento(2.0f),
      tEvaporacao(100.0f),
      ruidoSensor(0.15f),
      resolucaoSensor(0.25f) {}

ModeloTermico::ModeloTermico(const ParametrosModelo& p)
    : p_(p), th_(p.tAmb), ta_(p.tAmb), tf_(p.tAmb), ts_(p.tAmb), temAlimento_(false), semente_(12345u) {}

void ModeloTermico::reiniciar(float tInicial) {
  th_ = ta_ = ts_ = tInicial;
  tf_ = tInicial;
  temAlimento_ = false;
}

void ModeloTermico::inserirAlimento(float tAlimento) {
  tf_ = tAlimento;
  temAlimento_ = true;
}

void ModeloTermico::removerAlimento() { temAlimento_ = false; }

void ModeloTermico::passo(float dt, float potenciaPct, float ventoinhaPct, bool cestoAberto) {
  if (potenciaPct < 0) potenciaPct = 0;
  if (potenciaPct > 100) potenciaPct = 100;
  if (ventoinhaPct < 0) ventoinhaPct = 0;
  if (ventoinhaPct > 100) ventoinhaPct = 100;
  const float v = ventoinhaPct / 100.0f;

  // Sub-passos de no máximo 50 ms para estabilidade numérica.
  int n = static_cast<int>(ceilf(dt / 0.05f));
  if (n < 1) n = 1;
  const float h = dt / static_cast<float>(n);

  for (int i = 0; i < n; ++i) {
    const float P = p_.potenciaW * potenciaPct / 100.0f;
    const float gha = p_.gAqAr0 * (0.3f + 0.7f * v);
    const float gp = cestoAberto ? p_.gPerdaCestoAberto : p_.gPerda0 * (1.0f + 0.2f * v);
    const float qAlim = temAlimento_ ? p_.gArAlimento * (0.5f + 0.5f * v) * (ta_ - tf_) : 0.0f;

    const float dTh = (P - gha * (th_ - ta_)) / p_.cAquecedor;
    const float dTa = (gha * (th_ - ta_) - gp * (ta_ - p_.tAmb) - qAlim) / p_.cAr;
    float dTf = temAlimento_ ? qAlim / p_.cAlimento : 0.0f;
    if (tf_ >= p_.tEvaporacao && dTf > 0.0f) dTf = 0.0f;  // calor latente da água
    const float dTs = (ta_ - ts_) / p_.tauSensor;

    th_ += h * dTh;
    ta_ += h * dTa;
    tf_ += h * dTf;
    ts_ += h * dTs;
  }
}

float ModeloTermico::ruido() {
  // Soma de 4 uniformes (LCG) ~ aproximação gaussiana, média 0, desvio ~1.
  float s = 0.0f;
  for (int i = 0; i < 4; ++i) {
    semente_ = semente_ * 1664525u + 1013904223u;
    s += static_cast<float>(semente_ >> 8) / 16777216.0f;  // [0,1)
  }
  return (s - 2.0f) * 1.732f;
}

float ModeloTermico::lerSensor() {
  float x = ts_ + p_.ruidoSensor * ruido();
  if (p_.resolucaoSensor > 0.0f) x = roundf(x / p_.resolucaoSensor) * p_.resolucaoSensor;
  return x;
}

}  // namespace forno
