// =============================================================================
//  pid.h — Controlador PID discreto (núcleo portável: ESP32 e PC)
// -----------------------------------------------------------------------------
//  Características:
//   * forma posicional, período de amostragem variável (dt em segundos);
//   * derivada calculada sobre a MEDIÇÃO (e não sobre o erro) para evitar o
//     "derivative kick" quando o usuário altera o setpoint;
//   * filtro passa-baixa de 1ª ordem na derivada (atenua ruído do sensor);
//   * anti-windup por integração condicional (clamping): o integrador congela
//     quando a saída está saturada e o erro empurraria ainda mais a saturação;
//   * saída limitada a [saidaMin, saidaMax] (aqui: 0–100 % de potência).
//
//  Não depende do Arduino: compila com g++ no PC (testes e simulação SIL).
// =============================================================================
#pragma once

namespace forno {

struct ParametrosPid {
  float kp;        // ganho proporcional            [% / °C]
  float ki;        // ganho integral                [% / (°C·s)]
  float kd;        // ganho derivativo              [% · s / °C]
  float tauD;      // constante do filtro da derivada [s]
  float saidaMin;  // limite inferior da saída      [%]
  float saidaMax;  // limite superior da saída      [%]

  ParametrosPid()
      : kp(4.0f), ki(0.04f), kd(20.0f), tauD(4.0f), saidaMin(0.0f), saidaMax(100.0f) {}
};

class Pid {
 public:
  Pid();

  void configurar(const ParametrosPid& p);
  const ParametrosPid& parametros() const { return p_; }

  // Zera o integrador e a memória da derivada (início de um novo ciclo).
  void reiniciar(float medidaAtual);

  // Reinicia apenas a memória da derivada, preservando o integrador
  // (retomada sem "salto" após uma pausa).
  void retomar(float medidaAtual);

  // Calcula a saída. dt em segundos (> 0).
  float calcular(float setpoint, float medida, float dt);

  // Termos do último cálculo (úteis para depuração/telemetria).
  float termoP() const { return ultP_; }
  float termoI() const { return integral_; }
  float termoD() const { return ultD_; }

 private:
  static float limitar(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

  ParametrosPid p_;
  float integral_;          // acumulado já em unidades de saída [%]
  float medidaAnterior_;
  float derivadaFiltrada_;  // [°C/s]
  bool primeiro_;
  float ultP_;
  float ultD_;
};

}  // namespace forno
