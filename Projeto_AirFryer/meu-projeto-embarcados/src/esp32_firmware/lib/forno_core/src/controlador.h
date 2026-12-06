// =============================================================================
//  controlador.h — Máquina de estados + malha de controle do forno (portável)
// -----------------------------------------------------------------------------
//  Esta classe concentra TODA a lógica de tempo real "de decisão" do forno:
//  estados de operação, temporizador de cozimento, malha PID ou liga-desliga,
//  política da ventoinha e proteções (sobretemperatura, falha de sensor e
//  aquecimento ineficaz / "thermal runaway").
//
//  Ela não acessa hardware: recebe a temperatura medida e devolve potência do
//  aquecedor e velocidade da ventoinha. Assim o MESMO código roda:
//    - no ESP32 (tarefa FreeRTOS de controle, src/main.cpp);
//    - no PC, nos testes unitários e no simulador SIL (sim/).
// =============================================================================
#pragma once

#include <stdint.h>

#include "pid.h"

namespace forno {

enum class Estado : uint8_t {
  OCIOSO = 0,      // parado, aquecedor desligado
  PREAQUECENDO,    // aquecendo até (setpoint - faixa); temporizador parado
  COZINHANDO,      // mantém setpoint; temporizador decrementando
  PAUSADO,         // cesto aberto ou comando PAUSE; temporizador congelado
  RESFRIANDO,      // aquecedor desligado, ventoinha ligada (calor residual)
  FALHA            // condição insegura; exige comando RESET
};

enum class Falha : uint8_t {
  NENHUMA = 0,
  SOBRETEMPERATURA,      // temperatura >= limite de corte
  SENSOR,                // leituras inválidas consecutivas
  AQUECIMENTO_INEFICAZ,  // potência alta e temperatura não sobe ("runaway")
  PARADA_EMERGENCIA      // botão físico de parada pressionado
};

enum class ModoControle : uint8_t { PID = 0, LIGA_DESLIGA };

enum class Resultado : uint8_t {
  OK = 0,
  TEMP_FORA_FAIXA,
  TEMPO_FORA_FAIXA,
  ESTADO_INVALIDO,
  EM_FALHA,
  CESTO_ABERTO,
  PARAMETRO_INVALIDO,
  COMANDO_DESCONHECIDO,
  JSON_INVALIDO,
  FILA_CHEIA
};

// Bits de eventos (consumidos pelo laço principal: buzzer, logs etc.)
enum : uint8_t {
  EV_INICIO = 1u << 0,
  EV_PREAQUECIDO = 1u << 1,
  EV_CONCLUIDO = 1u << 2,
  EV_FALHA = 1u << 3,
  EV_PAUSA = 1u << 4,
  EV_RETOMADA = 1u << 5,
  EV_PARADO = 1u << 6
};

struct ConfigForno {
  // Faixas aceitas para os comandos
  float tempMin;            // °C
  float tempMax;            // °C (depende do sensor: DS18B20 mede até 125 °C)
  float tempCorte;          // °C — acima disso: FALHA imediata
  uint16_t tempoMinMin;     // min
  uint16_t tempoMaxMin;     // min
  // Lógica de operação
  float faixaPreaquecimento;   // °C — fim do preaquecimento: T >= SP - faixa
  uint8_t ventoinhaCozimento;  // %
  uint8_t ventoinhaPreaquecimento;
  uint8_t ventoinhaResfriamento;
  uint8_t ventoinhaPausa;      // cesto aberto: 0 % (não sopra ar quente no usuário)
  float tempResfriado;         // °C — fim do resfriamento
  uint32_t resfriamentoMinMs;
  uint32_t resfriamentoMaxMs;
  // Controle
  ModoControle modo;
  ParametrosPid pid;
  float histerese;             // °C (modo liga-desliga)
  // Proteção contra aquecimento ineficaz (inspirada no "thermal runaway"
  // de firmwares de impressoras 3D): se a potência ficar >= potenciaMin
  // durante janelaMs e a temperatura subir menos que elevacaoMin -> FALHA.
  float runawayPotenciaMin;    // %
  uint32_t runawayJanelaMs;
  float runawayElevacaoMin;    // °C
  uint8_t falhasSensorMax;     // leituras inválidas consecutivas toleradas

  ConfigForno();
};

struct Saidas {
  float potencia;      // 0–100 % (duty da saída proporcional no tempo)
  uint8_t ventoinha;   // 0–100 %
};

struct Telemetria {
  float temperatura;
  float setpoint;
  bool aquecedor;          // aquecedor habilitado neste período (potência > 0)
  uint8_t ventoinha;
  Estado estado;
  float potencia;
  uint32_t tempoRestanteS;
  uint32_t tempoTotalS;
  bool cestoFechado;
  Falha falha;
  ModoControle modo;
};

class ControladorForno {
 public:
  explicit ControladorForno(const ConfigForno& cfg = ConfigForno());

  // ---- Comandos (vindos da HMI via UART ou de botões locais) --------------
  Resultado iniciar(uint16_t tempoMin, float tempAlvo);
  Resultado parar();
  Resultado pausar();
  Resultado retomar();
  Resultado ajustar(float tempAlvo, int32_t tempoMin /* < 0 = mantém */);
  Resultado resetarFalha();
  Resultado paradaEmergencia();
  Resultado configurarModo(ModoControle modo);
  Resultado configurarPid(float kp, float ki, float kd);
  Resultado configurarHisterese(float h);
  Resultado configurarVentoinha(uint8_t pct);

  // ---- Passo periódico (chamado a cada período de controle) ---------------
  //  agoraMs      : tempo monotônico em ms
  //  temperatura  : última leitura do sensor (°C)
  //  leituraValida: false se o sensor falhou nesta leitura
  //  cestoFechado : estado da chave do cesto (interlock)
  void atualizar(uint32_t agoraMs, float temperatura, bool leituraValida, bool cestoFechado);

  Saidas saidas() const { return saidas_; }
  Telemetria telemetria() const;
  Estado estado() const { return estado_; }
  Falha falha() const { return falha_; }
  float setpoint() const { return setpoint_; }
  const ConfigForno& config() const { return cfg_; }
  const Pid& pid() const { return pid_; }

  // Retorna e limpa os eventos ocorridos desde a última chamada.
  uint8_t consumirEventos();

  static const char* nomeEstado(Estado e);
  static const char* nomeFalha(Falha f);
  static const char* nomeResultado(Resultado r);
  static const char* nomeModo(ModoControle m);

 private:
  void entrarEstado(Estado novo);
  void entrarFalha(Falha f);
  float calcularPotencia(float dt);
  void verificarRunaway(float potencia);
  bool ventilacaoResidual();

  ConfigForno cfg_;
  Pid pid_;
  Estado estado_;
  Estado estadoAntesPausa_;
  bool pausaPorComando_;
  Falha falha_;
  Saidas saidas_;

  float setpoint_;
  uint32_t tempoTotalMs_;
  int32_t tempoRestanteMs_;

  float temperatura_;        // última temperatura válida
  bool temperaturaConhecida_;
  uint8_t falhasSensor_;
  bool cestoFechado_;
  bool ligadoOnOff_;
  bool ventilacaoResidual_;

  uint32_t agoraMs_;
  uint32_t ultimoPassoMs_;
  bool primeiroPasso_;
  uint32_t inicioEstadoMs_;

  bool runawayAtivo_;
  uint32_t runawayInicioMs_;
  float runawayTempInicio_;

  uint8_t eventos_;
};

}  // namespace forno
