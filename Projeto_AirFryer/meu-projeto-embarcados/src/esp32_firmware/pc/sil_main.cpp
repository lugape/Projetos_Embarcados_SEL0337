// =============================================================================
//  sil_main.cpp — Simulador "Software-in-the-Loop" do ESP32
// -----------------------------------------------------------------------------
//  Executa no PC o MESMO núcleo do firmware (controlador, PID, protocolo) com
//  um modelo térmico da air fryer no lugar do hardware, e expõe uma porta
//  serial VIRTUAL (pseudo-terminal, /dev/pts/N). O software da Raspberry Pi
//  conecta-se a essa porta exatamente como se fosse o UART do ESP32:
//
//      ./sil_forno --link /tmp/ttyFORNO &
//      python3 -m forno_hmi --porta /tmp/ttyFORNO
//
//  Opções:
//    --link CAMINHO       cria um link simbólico para o pty (padrão /tmp/ttyFORNO)
//    --velocidade N       acelera o tempo simulado N vezes (padrão 1 = tempo real)
//    --sem-alimento       não insere carga térmica (alimento) ao iniciar
//    --cesto A:D          abre o cesto A s após o START por D s (ex. 480:20)
//    --t-amb C            temperatura ambiente
//    --duracao S          encerra após S segundos simulados (0 = infinito)
// =============================================================================
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <string>

#include "controlador.h"
#include "modelo_termico.h"
#include "protocolo.h"

using namespace forno;

static volatile sig_atomic_t g_rodando = 1;
static void aoSinal(int) { g_rodando = 0; }

struct Opcoes {
  std::string link = "/tmp/ttyFORNO";
  double velocidade = 1.0;
  bool alimento = true;
  double cestoAbre = -1, cestoDur = 0;
  double tAmb = 25.0;
  double duracao = 0;
};

static Opcoes lerOpcoes(int argc, char** argv) {
  Opcoes o;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto prox = [&]() -> const char* {
      if (i + 1 >= argc) {
        fprintf(stderr, "faltou valor para %s\n", a.c_str());
        exit(2);
      }
      return argv[++i];
    };
    if (a == "--link") o.link = prox();
    else if (a == "--velocidade") o.velocidade = atof(prox());
    else if (a == "--sem-alimento") o.alimento = false;
    else if (a == "--cesto") {
      if (sscanf(prox(), "%lf:%lf", &o.cestoAbre, &o.cestoDur) != 2) {
        fprintf(stderr, "--cesto espera A:D\n");
        exit(2);
      }
    } else if (a == "--t-amb") o.tAmb = atof(prox());
    else if (a == "--duracao") o.duracao = atof(prox());
    else {
      fprintf(stderr, "opção desconhecida: %s\n", a.c_str());
      exit(2);
    }
  }
  if (o.velocidade <= 0) o.velocidade = 1;
  return o;
}

// Cria o pseudo-terminal (lado mestre = "ESP32"; lado escravo = "UART" vista pela RPi)
static int abrirPty(std::string& nomeEscravo, int& fdEscravo) {
  int m = posix_openpt(O_RDWR | O_NOCTTY);
  if (m < 0 || grantpt(m) != 0 || unlockpt(m) != 0) {
    perror("posix_openpt");
    exit(1);
  }
  nomeEscravo = ptsname(m);
  // Mantém o escravo aberto (evita EIO quando o cliente fecha/reabre) e em modo raw.
  fdEscravo = open(nomeEscravo.c_str(), O_RDWR | O_NOCTTY);
  struct termios tio;
  tcgetattr(fdEscravo, &tio);
  cfmakeraw(&tio);
  cfsetispeed(&tio, B115200);
  cfsetospeed(&tio, B115200);
  tcsetattr(fdEscravo, TCSANOW, &tio);
  fcntl(m, F_SETFL, fcntl(m, F_GETFL) | O_NONBLOCK);
  return m;
}

static void escrever(int fd, const char* s, size_t n) {
  while (n > 0) {
    ssize_t w = write(fd, s, n);
    if (w < 0) {
      if (errno == EAGAIN || errno == EINTR) {
        usleep(1000);
        continue;
      }
      return;
    }
    s += w;
    n -= static_cast<size_t>(w);
  }
}

static void dormirAte(struct timespec& alvo, long passoNs) {
  alvo.tv_nsec += passoNs;
  while (alvo.tv_nsec >= 1000000000L) {
    alvo.tv_nsec -= 1000000000L;
    alvo.tv_sec += 1;
  }
  clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &alvo, nullptr);
}

int main(int argc, char** argv) {
  const Opcoes op = lerOpcoes(argc, argv);
  signal(SIGINT, aoSinal);
  signal(SIGTERM, aoSinal);

  std::string escravo;
  int fdEscravo = -1;
  const int fd = abrirPty(escravo, fdEscravo);
  unlink(op.link.c_str());
  if (symlink(escravo.c_str(), op.link.c_str()) != 0) perror("symlink");
  fprintf(stderr, "[SIL] porta serial virtual: %s -> %s (velocidade x%.1f)\n", op.link.c_str(),
          escravo.c_str(), op.velocidade);

  ParametrosModelo pm;
  pm.tAmb = static_cast<float>(op.tAmb);
  ModeloTermico planta(pm);
  planta.reiniciar(pm.tAmb);

  ControladorForno ctl;  // mesma configuração padrão do firmware (sensor de alta temperatura)

  const uint32_t PASSO_MS = 50;          // integração da planta e saída proporcional
  const uint32_t PERIODO_SENSOR_MS = 500;
  const uint32_t PERIODO_CONTROLE_MS = 1000;
  const uint32_t JANELA_AQUECEDOR_MS = 2000;
  const uint32_t TIMEOUT_LINK_MS = 5000;

  uint32_t tMs = 0;
  uint32_t seq = 0;
  uint32_t ultimoRxMs = 0;
  bool houveRx = false;
  float leitura = planta.lerSensor();
  double tStart = -1;  // tempo simulado do último START aceito
  std::string rx;
  Estado estadoAnterior = ctl.estado();

  struct timespec alvo;
  clock_gettime(CLOCK_MONOTONIC, &alvo);
  const long passoNs = static_cast<long>(PASSO_MS * 1e6 / op.velocidade);

  auto enviarTelemetria = [&]() {
    char buf[TAMANHO_MAX_LINHA];
    InfoEnlace e;
    e.link = houveRx && (tMs - ultimoRxMs) < TIMEOUT_LINK_MS;
    e.seq = ++seq;
    e.tMs = tMs;
    const size_t n = formatarTelemetria(ctl.telemetria(), e, buf, sizeof(buf));
    if (n) escrever(fd, buf, n);
  };

  while (g_rodando) {
    // ---- Recepção (comandos da RPi) --------------------------------------
    char tmp[256];
    for (;;) {
      ssize_t r = read(fd, tmp, sizeof(tmp));
      if (r <= 0) break;
      rx.append(tmp, static_cast<size_t>(r));
    }
    size_t pos;
    while ((pos = rx.find('\n')) != std::string::npos) {
      std::string linha = rx.substr(0, pos);
      rx.erase(0, pos + 1);
      if (!linha.empty() && linha.back() == '\r') linha.pop_back();
      if (linha.empty()) continue;
      houveRx = true;
      ultimoRxMs = tMs;
      char resp[TAMANHO_MAX_LINHA];
      Comando cmd;
      if (linha.size() >= TAMANHO_MAX_LINHA || !interpretarComando(linha.c_str(), cmd)) {
        const size_t n = formatarAck("?", Resultado::JSON_INVALIDO, resp, sizeof(resp));
        escrever(fd, resp, n);
        continue;
      }
      const Resultado res = executarComando(ctl, cmd);
      const size_t n = formatarAck(cmd.nome, res, resp, sizeof(resp));
      escrever(fd, resp, n);
      if (cmd.tipo != TipoComando::PING) {
        fprintf(stderr, "[SIL t=%7.1fs] cmd %-6s -> %s\n", tMs / 1000.0, cmd.nome,
                ControladorForno::nomeResultado(res));
      }
      if (cmd.tipo == TipoComando::STATUS) enviarTelemetria();
      if (cmd.tipo == TipoComando::START && res == Resultado::OK) {
        tStart = tMs / 1000.0;
        if (op.alimento) planta.inserirAlimento(5.0f);  // ex.: batata congelada/resfriada
      }
    }

    // ---- Cenário: abertura do cesto (ex.: chacoalhar as batatas) ----------
    bool cestoAberto = false;
    if (tStart >= 0 && op.cestoAbre >= 0) {
      const double rel = tMs / 1000.0 - tStart;
      cestoAberto = rel >= op.cestoAbre && rel < op.cestoAbre + op.cestoDur;
    }

    // ---- Planta: saída proporcional no tempo (igual à tarefa do ESP32) -----
    const Saidas s = ctl.saidas();
    const uint32_t fase = tMs % JANELA_AQUECEDOR_MS;
    const bool rele = !cestoAberto && fase < static_cast<uint32_t>(s.potencia * JANELA_AQUECEDOR_MS / 100.0f);
    planta.passo(PASSO_MS / 1000.0f, rele ? 100.0f : 0.0f, s.ventoinha, cestoAberto);

    tMs += PASSO_MS;
    if (tMs % PERIODO_SENSOR_MS == 0) leitura = planta.lerSensor();
    if (tMs % PERIODO_CONTROLE_MS == 0) {
      ctl.atualizar(tMs, leitura, true, !cestoAberto);
      const uint8_t ev = ctl.consumirEventos();
      if (ctl.estado() != estadoAnterior || ev) {
        fprintf(stderr, "[SIL t=%7.1fs] %s -> %s  T=%.1f °C (ar %.1f, alimento %.1f)\n", tMs / 1000.0,
                ControladorForno::nomeEstado(estadoAnterior), ControladorForno::nomeEstado(ctl.estado()),
                leitura, planta.tAr(), planta.tAlimento());
        estadoAnterior = ctl.estado();
        if (ctl.estado() == Estado::OCIOSO) planta.removerAlimento();
      }
      enviarTelemetria();
    }

    if (op.duracao > 0 && tMs / 1000.0 >= op.duracao) break;
    dormirAte(alvo, passoNs);
  }

  unlink(op.link.c_str());
  close(fdEscravo);
  close(fd);
  fprintf(stderr, "[SIL] encerrado\n");
  return 0;
}
