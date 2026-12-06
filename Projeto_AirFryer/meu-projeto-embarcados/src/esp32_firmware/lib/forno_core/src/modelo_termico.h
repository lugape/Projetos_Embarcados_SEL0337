// =============================================================================
//  modelo_termico.h — Modelo térmico simplificado de uma air fryer (planta)
// -----------------------------------------------------------------------------
//  Usado em dois lugares:
//   1) no firmware compilado com SENSOR_TIPO=SENSOR_SIMULADO ("sensor virtual"),
//      para demonstrar a malha fechada só com LEDs, sem resistência real;
//   2) no simulador SIL do PC (sim/), que roda o mesmo núcleo de controle.
//
//  Estados (modelo de parâmetros concentrados, 4ª ordem):
//    Th : temperatura do elemento aquecedor          [°C]
//    Ta : temperatura do ar na câmara (cesto)        [°C]
//    Tf : temperatura do alimento                    [°C]
//    Ts : leitura do sensor (atraso de 1ª ordem)     [°C]
//
//    Ch·dTh/dt = P·u − Gha(v)·(Th − Ta)
//    Ca·dTa/dt = Gha(v)·(Th − Ta) − Gp(v,c)·(Ta − Tamb) − Gaf·(Ta − Tf)
//    Cf·dTf/dt = Gaf·(Ta − Tf)          (limitada a 100 °C: evaporação da água)
//    τs·dTs/dt = Ta − Ts
//
//  Gha cresce com a ventoinha (convecção forçada); Gp cresce muito quando o
//  cesto é aberto. Os parâmetros são ESTIMATIVAS de ordem de grandeza para um
//  aparelho de ~1,7 kW / ~5 L — não foram identificados em um equipamento
//  real; servem para exercitar a lógica de controle (ver README, Parte 3).
// =============================================================================
#pragma once

#include <stdint.h>

namespace forno {

struct ParametrosModelo {
  float potenciaW;        // potência nominal do aquecedor [W]
  float tAmb;             // temperatura ambiente [°C]
  float cAquecedor;       // capacidade térmica do elemento [J/K]
  float cAr;              // capacidade térmica efetiva ar+cesto+paredes [J/K]
  float gAqAr0;           // condutância elemento->ar com ventoinha a 100 % [W/K]
  float gPerda0;          // perdas para o ambiente, cesto fechado [W/K]
  float gPerdaCestoAberto;// perdas com o cesto aberto [W/K]
  float tauSensor;        // constante de tempo do sensor [s]
  float cAlimento;        // capacidade térmica do alimento [J/K] (~500 g batata)
  float gArAlimento;      // condutância ar->alimento [W/K]
  float tEvaporacao;      // °C
  float ruidoSensor;      // desvio padrão aproximado do ruído [°C]
  float resolucaoSensor;  // quantização [°C] (0,25 = MAX6675; 0,0625 = DS18B20)

  ParametrosModelo();
};

class ModeloTermico {
 public:
  explicit ModeloTermico(const ParametrosModelo& p = ParametrosModelo());

  void reiniciar(float tInicial);
  void inserirAlimento(float tAlimento);
  void removerAlimento();

  // Avança dt segundos. potenciaPct: 0–100 (estado instantâneo do relé/SSR
  // ou média do período); ventoinhaPct: 0–100.
  void passo(float dt, float potenciaPct, float ventoinhaPct, bool cestoAberto);

  // Leitura "do sensor": Ts + ruído, quantizada.
  float lerSensor();

  float tAquecedor() const { return th_; }
  float tAr() const { return ta_; }
  float tAlimento() const { return tf_; }
  float tSensor() const { return ts_; }
  bool temAlimento() const { return temAlimento_; }

 private:
  float ruido();

  ParametrosModelo p_;
  float th_, ta_, tf_, ts_;
  bool temAlimento_;
  uint32_t semente_;
};

}  // namespace forno
