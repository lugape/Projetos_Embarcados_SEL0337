// =============================================================================
//  testes.cpp — Testes unitários do núcleo de controle, executados no PC
//  (o mesmo código de lib/forno_core/ que roda no ESP32).
//
//  Uso:  make -C src/esp32_firmware/pc test
// =============================================================================
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "controlador.h"
#include "modelo_termico.h"
#include "pid.h"
#include "protocolo.h"

using namespace forno;

static int g_falhas = 0;
static int g_verificacoes = 0;

#define VERIFICA(cond)                                                    \
  do {                                                                    \
    ++g_verificacoes;                                                     \
    if (!(cond)) {                                                        \
      ++g_falhas;                                                         \
      fprintf(stderr, "  FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    }                                                                     \
  } while (0)

#define PERTO(a, b, tol) VERIFICA(fabs((double)(a) - (double)(b)) <= (tol))

// Avança o controlador n segundos com temperatura constante.
static uint32_t g_t = 0;
static void passos(ControladorForno& c, int n, float temp, bool valida = true, bool cesto = true) {
  for (int i = 0; i < n; ++i) {
    g_t += 1000;
    c.atualizar(g_t, temp, valida, cesto);
  }
}

static void teste_pid_saturacao_e_antiwindup() {
  printf("PID: saturação e anti-windup\n");
  Pid pid;
  ParametrosPid p;
  p.kp = 4; p.ki = 0.04f; p.kd = 0;
  pid.configurar(p);
  pid.reiniciar(25);
  // Erro grande por muito tempo: saída deve saturar em 100 e o integrador
  // NÃO pode crescer sem limite (anti-windup).
  float u = 0;
  for (int i = 0; i < 600; ++i) u = pid.calcular(200, 25, 1.0f);
  PERTO(u, 100.0f, 1e-3);
  VERIFICA(pid.termoI() <= 100.0f);
  // Ao ultrapassar o setpoint, a saída deve cair rapidamente (sem "windup").
  u = pid.calcular(200, 205, 1.0f);
  VERIFICA(u < 50.0f);
  // Saída nunca negativa.
  for (int i = 0; i < 50; ++i) u = pid.calcular(100, 250, 1.0f);
  VERIFICA(u >= 0.0f);
}

static void teste_pid_derivada_sobre_medicao() {
  printf("PID: degrau de setpoint não gera pico derivativo\n");
  Pid pid;
  ParametrosPid p;
  p.kp = 0; p.ki = 0; p.kd = 50;
  pid.configurar(p);
  pid.reiniciar(100);
  float u = pid.calcular(100, 100, 1.0f);
  u = pid.calcular(200, 100, 1.0f);  // setpoint salta 100 °C, medição parada
  PERTO(u, 0.0f, 1e-3);              // só P e I reagiriam; D fica em zero
}

static void teste_fsm_ciclo_completo() {
  printf("FSM: ciclo completo OCIOSO->PREAQ->COZ->RESF->OCIOSO\n");
  g_t = 0;
  ControladorForno c;
  passos(c, 1, 25);
  VERIFICA(c.estado() == Estado::OCIOSO);
  VERIFICA(c.iniciar(1, 200) == Resultado::OK);
  VERIFICA(c.estado() == Estado::PREAQUECENDO);
  VERIFICA(c.consumirEventos() & EV_INICIO);

  passos(c, 30, 150);  // preaquecendo: temporizador parado
  VERIFICA(c.estado() == Estado::PREAQUECENDO);
  VERIFICA(c.telemetria().tempoRestanteS == 60);
  VERIFICA(c.saidas().potencia > 90.0f);
  VERIFICA(c.saidas().ventoinha == 100);

  passos(c, 1, 196);  // entra na faixa de 5 °C
  VERIFICA(c.estado() == Estado::COZINHANDO);
  VERIFICA(c.consumirEventos() & EV_PREAQUECIDO);

  passos(c, 30, 200);
  VERIFICA(c.estado() == Estado::COZINHANDO);
  VERIFICA(c.telemetria().tempoRestanteS == 30);
  VERIFICA(c.saidas().ventoinha == 80);

  passos(c, 30, 200);
  VERIFICA(c.estado() == Estado::RESFRIANDO);
  VERIFICA(c.consumirEventos() & EV_CONCLUIDO);
  PERTO(c.saidas().potencia, 0.0f, 1e-6);
  VERIFICA(c.saidas().ventoinha == 100);

  passos(c, 20, 55);  // abaixo de 60 °C e após o tempo mínimo
  VERIFICA(c.estado() == Estado::OCIOSO);
  VERIFICA(c.saidas().ventoinha == 0);
}

static void teste_resfriamento_por_tempo_maximo() {
  printf("FSM: resfriamento encerrado pelo tempo máximo mantém a ventoinha\n");
  g_t = 0;
  ControladorForno c;
  passos(c, 1, 199);
  c.iniciar(1, 200);
  passos(c, 60, 200);
  VERIFICA(c.estado() == Estado::RESFRIANDO);
  passos(c, 120, 150);  // ainda quente após 120 s
  VERIFICA(c.estado() == Estado::OCIOSO);
  VERIFICA(c.saidas().ventoinha == 100);  // sem "soluço" da ventoinha na transição
  passos(c, 5, 65);   // entre 60 e 70 °C: histerese mantém ligada
  VERIFICA(c.saidas().ventoinha == 100);
  passos(c, 1, 59);   // esfriou
  VERIFICA(c.saidas().ventoinha == 0);
  passos(c, 1, 65);   // não religa abaixo de 70 °C
  VERIFICA(c.saidas().ventoinha == 0);
}

static void teste_validacao_de_comandos() {
  printf("FSM: validação de parâmetros e de estado\n");
  g_t = 0;
  ControladorForno c;
  passos(c, 1, 25);
  VERIFICA(c.iniciar(15, 300) == Resultado::TEMP_FORA_FAIXA);
  VERIFICA(c.iniciar(15, 10) == Resultado::TEMP_FORA_FAIXA);
  VERIFICA(c.iniciar(0, 180) == Resultado::TEMPO_FORA_FAIXA);
  VERIFICA(c.iniciar(61, 180) == Resultado::TEMPO_FORA_FAIXA);
  VERIFICA(c.retomar() == Resultado::ESTADO_INVALIDO);
  VERIFICA(c.pausar() == Resultado::ESTADO_INVALIDO);
  VERIFICA(c.parar() == Resultado::OK);  // idempotente
  passos(c, 1, 25, true, false);         // cesto aberto
  VERIFICA(c.iniciar(10, 180) == Resultado::CESTO_ABERTO);
  passos(c, 1, 25, true, true);
  VERIFICA(c.iniciar(10, 180) == Resultado::OK);
  VERIFICA(c.iniciar(10, 180) == Resultado::ESTADO_INVALIDO);  // já rodando
}

static void teste_pausa_por_cesto_congela_tempo() {
  printf("FSM: cesto aberto pausa, congela o tempo e retoma sozinho\n");
  g_t = 0;
  ControladorForno c;
  passos(c, 1, 199);
  VERIFICA(c.iniciar(2, 200) == Resultado::OK);
  VERIFICA(c.estado() == Estado::COZINHANDO);  // já quente: pula preaquecimento
  passos(c, 10, 200);
  const uint32_t antes = c.telemetria().tempoRestanteS;
  passos(c, 20, 190, true, false);  // cesto aberto 20 s
  VERIFICA(c.estado() == Estado::PAUSADO);
  PERTO(c.saidas().potencia, 0.0f, 1e-6);
  VERIFICA(c.saidas().ventoinha == 0);
  VERIFICA(c.telemetria().tempoRestanteS == antes);
  passos(c, 1, 190, true, true);  // fecha o cesto
  VERIFICA(c.estado() == Estado::COZINHANDO);
  VERIFICA(c.saidas().potencia > 0.0f);
  // Pausa por comando exige RESUME explícito.
  VERIFICA(c.pausar() == Resultado::OK);
  passos(c, 5, 195);
  VERIFICA(c.estado() == Estado::PAUSADO);
  VERIFICA(c.retomar() == Resultado::OK);
  VERIFICA(c.estado() == Estado::COZINHANDO);
}

static void teste_protecoes() {
  printf("Proteções: sobretemperatura, sensor, runaway, reset\n");
  {
    g_t = 0;
    ControladorForno c;
    passos(c, 1, 25);
    c.iniciar(10, 200);
    passos(c, 1, 260);  // acima do corte (250)
    VERIFICA(c.estado() == Estado::FALHA);
    VERIFICA(c.falha() == Falha::SOBRETEMPERATURA);
    PERTO(c.saidas().potencia, 0.0f, 1e-6);
    VERIFICA(c.iniciar(10, 200) == Resultado::EM_FALHA);
    VERIFICA(c.resetarFalha() == Resultado::EM_FALHA);  // ainda quente demais
    passos(c, 1, 100);
    VERIFICA(c.resetarFalha() == Resultado::OK);
    VERIFICA(c.estado() == Estado::OCIOSO);
  }
  {
    g_t = 0;
    ControladorForno c;
    passos(c, 1, 25);
    c.iniciar(10, 200);
    passos(c, 2, 0, false);  // 2 leituras inválidas: ainda tolera
    VERIFICA(c.estado() != Estado::FALHA);
    passos(c, 1, 0, false);  // 3ª: falha
    VERIFICA(c.falha() == Falha::SENSOR);
    VERIFICA(c.saidas().ventoinha == 100);
  }
  {
    g_t = 0;
    ControladorForno c;
    passos(c, 1, 25);
    c.iniciar(10, 200);
    passos(c, 125, 25);  // potência 100 % por 2 min e nada de subir
    VERIFICA(c.falha() == Falha::AQUECIMENTO_INEFICAZ);
  }
  {
    g_t = 0;
    ControladorForno c;
    passos(c, 1, 25);
    c.iniciar(10, 200);
    c.paradaEmergencia();
    VERIFICA(c.falha() == Falha::PARADA_EMERGENCIA);
    passos(c, 1, 30);
    VERIFICA(c.resetarFalha() == Resultado::OK);
  }
}

static void teste_modo_liga_desliga() {
  printf("Controle liga-desliga com histerese\n");
  g_t = 0;
  ControladorForno c;
  c.configurarModo(ModoControle::LIGA_DESLIGA);
  c.configurarHisterese(3);
  passos(c, 1, 199);
  c.iniciar(10, 200);
  passos(c, 1, 196.5f);
  PERTO(c.saidas().potencia, 100.0f, 1e-6);  // abaixo de SP-h: liga
  passos(c, 1, 198.0f);
  PERTO(c.saidas().potencia, 100.0f, 1e-6);  // dentro da banda: mantém
  passos(c, 1, 200.2f);
  PERTO(c.saidas().potencia, 0.0f, 1e-6);    // atingiu SP: desliga
  passos(c, 1, 198.0f);
  PERTO(c.saidas().potencia, 0.0f, 1e-6);    // dentro da banda: mantém
}

static void teste_protocolo() {
  printf("Protocolo JSON\n");
  Comando cmd;
  // Exemplo literal do roteiro:
  VERIFICA(interpretarComando("{\"comando\": \"START\", \"tempo_min\": 15, \"temp_target\": 200}", cmd));
  VERIFICA(cmd.tipo == TipoComando::START);
  VERIFICA(cmd.temTempo && cmd.tempoMin == 15);
  VERIFICA(cmd.temTemp);
  PERTO(cmd.tempAlvo, 200.0f, 1e-4);
  VERIFICA(strcmp(cmd.nome, "START") == 0);

  VERIFICA(interpretarComando("{\"comando\":\"SET\",\"temp_target\":187.5}", cmd));
  VERIFICA(cmd.tipo == TipoComando::SET && !cmd.temTempo);
  PERTO(cmd.tempAlvo, 187.5f, 1e-4);

  VERIFICA(interpretarComando("{\"comando\":\"CONFIG\",\"modo\":\"LIGA_DESLIGA\",\"kp\":2}", cmd));
  VERIFICA(cmd.tipo == TipoComando::CONFIG && cmd.temModo && cmd.modo == ModoControle::LIGA_DESLIGA);
  VERIFICA(cmd.temKp && !cmd.temKi);

  VERIFICA(interpretarComando("{\"comando\":\"FOO\"}", cmd));
  VERIFICA(cmd.tipo == TipoComando::DESCONHECIDO);
  VERIFICA(!interpretarComando("{\"comando\":", cmd));
  VERIFICA(cmd.tipo == TipoComando::INVALIDO);
  VERIFICA(!interpretarComando("{\"tempo_min\":3}", cmd));
  VERIFICA(!interpretarComando("[1,2,3]", cmd));

  // Execução: START sem parâmetros obrigatórios é rejeitado.
  g_t = 0;
  ControladorForno c;
  passos(c, 1, 185.53f);
  interpretarComando("{\"comando\":\"START\",\"tempo_min\":15}", cmd);
  VERIFICA(executarComando(c, cmd) == Resultado::PARAMETRO_INVALIDO);
  interpretarComando("{\"comando\":\"START\",\"tempo_min\":15,\"temp_target\":200}", cmd);
  VERIFICA(executarComando(c, cmd) == Resultado::OK);
  interpretarComando("{\"comando\":\"CONFIG\",\"ventoinha\":150}", cmd);
  VERIFICA(executarComando(c, cmd) == Resultado::PARAMETRO_INVALIDO);

  // Telemetria contém os campos do roteiro, em uma única linha.
  passos(c, 1, 185.53f);
  char buf[TAMANHO_MAX_LINHA];
  InfoEnlace e;
  e.link = true; e.seq = 7; e.tMs = 1234;
  const size_t n = formatarTelemetria(c.telemetria(), e, buf, sizeof(buf));
  VERIFICA(n > 0 && n < sizeof(buf));
  VERIFICA(buf[n - 1] == '\n');
  VERIFICA(strchr(buf, '\n') == buf + n - 1);
  const std::string s(buf);
  VERIFICA(s.find("\"temp_atual\":185.5") != std::string::npos);
  VERIFICA(s.find("\"setpoint\":200") != std::string::npos);
  VERIFICA(s.find("\"status_heater\":1") != std::string::npos);
  VERIFICA(s.find("\"fan_speed\":100") != std::string::npos);
  VERIFICA(s.find("\"estado\":\"PREAQUECENDO\"") != std::string::npos);
  printf("  exemplo de telemetria: %s", buf);

  const size_t m = formatarAck("START", Resultado::TEMP_FORA_FAIXA, buf, sizeof(buf));
  VERIFICA(m > 0);
  VERIFICA(std::string(buf) == "{\"ack\":\"START\",\"ok\":false,\"erro\":\"temp_fora_da_faixa\"}\n");
  formatarAck("STOP", Resultado::OK, buf, sizeof(buf));
  VERIFICA(std::string(buf) == "{\"ack\":\"STOP\",\"ok\":true}\n");
  // Buffer pequeno demais: não escreve lixo.
  char pequeno[8];
  VERIFICA(formatarAck("STOP", Resultado::OK, pequeno, sizeof(pequeno)) == 0);
}

static void teste_malha_fechada_com_modelo() {
  printf("Malha fechada (PID + modelo térmico): estabilidade e erro\n");
  ParametrosModelo pm;
  pm.ruidoSensor = 0.0f;
  ModeloTermico planta(pm);
  planta.reiniciar(25);
  ControladorForno c;
  uint32_t t = 0;
  c.atualizar(t, planta.lerSensor(), true, true);
  VERIFICA(c.iniciar(15, 200) == Resultado::OK);
  planta.inserirAlimento(5);
  float maxT = 0, somaErro2 = 0;
  int amostras = 0;
  int tPreaq = -1;
  for (int s = 0; s < 1500 && c.estado() != Estado::OCIOSO; ++s) {
    for (int k = 0; k < 20; ++k) {  // 20 × 50 ms, saída proporcional no tempo (janela 2 s)
      const uint32_t fase = (t + k * 50) % 2000;
      const float inst = (fase < c.saidas().potencia * 20.0f) ? 100.0f : 0.0f;
      planta.passo(0.05f, inst, c.saidas().ventoinha, false);
    }
    t += 1000;
    c.atualizar(t, planta.lerSensor(), true, true);
    if (c.estado() == Estado::COZINHANDO) {
      if (tPreaq < 0) tPreaq = s;
      const float T = planta.tSensor();
      if (T > maxT) maxT = T;
      if (c.telemetria().tempoRestanteS < 600) {  // após 5 min de cozimento
        somaErro2 += (T - 200) * (T - 200);
        ++amostras;
      }
    }
  }
  const float rms = amostras ? sqrtf(somaErro2 / amostras) : 99;
  printf("  preaquecimento: %d s | máx. no cozimento: %.1f °C | erro RMS (regime): %.2f °C\n",
         tPreaq, maxT, rms);
  VERIFICA(tPreaq > 60 && tPreaq < 400);
  VERIFICA(maxT < 210.0f);     // sobressinal < 10 °C
  VERIFICA(rms < 2.0f);        // regime: erro RMS < 2 °C
  VERIFICA(c.falha() == Falha::NENHUMA);
}

int main() {
  teste_pid_saturacao_e_antiwindup();
  teste_pid_derivada_sobre_medicao();
  teste_fsm_ciclo_completo();
  teste_resfriamento_por_tempo_maximo();
  teste_validacao_de_comandos();
  teste_pausa_por_cesto_congela_tempo();
  teste_protecoes();
  teste_modo_liga_desliga();
  teste_protocolo();
  teste_malha_fechada_com_modelo();
  printf("\n%d verificações, %d falha(s)\n", g_verificacoes, g_falhas);
  return g_falhas == 0 ? 0 : 1;
}
