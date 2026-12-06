#!/usr/bin/env python3
"""Gera docs/esquematico.pdf (diagrama de blocos + fiação) e as figuras PNG do README.

Requer: pip install matplotlib schemdraw pypdf
Uso:    python3 docs/gerar_esquematico.py
"""
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import schemdraw  # noqa: E402
import schemdraw.elements as elm  # noqa: E402
from matplotlib.backends.backend_pdf import PdfPages  # noqa: E402
from matplotlib.patches import FancyArrowPatch, FancyBboxPatch  # noqa: E402

AQUI = Path(__file__).parent
IMG = AQUI / "img"
IMG.mkdir(exist_ok=True)
A4 = (11.69, 8.27)  # paisagem, polegadas

AZUL, LARANJA, VERDE, CINZA, VERMELHO, ROXO = "#1d4ed8", "#c2410c", "#15803d", "#6b7280", "#b91c1c", "#7c3aed"
FUNDO_RPI, FUNDO_ESP, FUNDO_POT = "#eef2ff", "#fff7ed", "#fef2f2"

schemdraw.config(fontsize=9, lw=1.1)


# =============================================================================
# Utilidades de desenho (matplotlib)
# =============================================================================
def caixa(ax, x, y, w, h, texto, cor="#ffffff", borda="#374151", fs=8.5, peso="normal", estilo="round,pad=0.02",
          alinh="center", ls="-"):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle=estilo, fc=cor, ec=borda, lw=1.0, ls=ls))
    if texto:
        tx = x + w / 2 if alinh == "center" else x + 0.012
        ax.text(tx, y + h / 2, texto, ha=alinh, va="center", fontsize=fs, weight=peso, linespacing=1.25)


def seta(ax, p1, p2, texto="", cor="#374151", dupla=False, fs=7.5, desloc=(0, 0.012), estilo="-|>", ls="-",
         rot=0):
    ax.add_patch(FancyArrowPatch(p1, p2, arrowstyle=("<|-|>" if dupla else estilo), mutation_scale=9, color=cor,
                                 lw=1.1, ls=ls, shrinkA=0, shrinkB=0))
    if texto:
        xm, ym = (p1[0] + p2[0]) / 2 + desloc[0], (p1[1] + p2[1]) / 2 + desloc[1]
        ax.text(xm, ym, texto, ha="center", va="bottom", fontsize=fs, color=cor, rotation=rot,
                bbox=dict(fc="white", ec="none", pad=0.6, alpha=0.9))


def moldura(fig, titulo, folha, subtitulo=""):
    ax = fig.add_axes([0, 0, 1, 1])
    ax.set_xlim(0, 1)
    ax.set_ylim(0, 1)
    ax.axis("off")
    ax.add_patch(FancyBboxPatch((0.012, 0.015), 0.976, 0.97, boxstyle="square,pad=0", fc="none", ec="#111", lw=1.2))
    # Carimbo
    ax.add_patch(FancyBboxPatch((0.62, 0.015), 0.368, 0.065, boxstyle="square,pad=0", fc="#f9fafb", ec="#111", lw=1))
    ax.text(0.63, 0.062, "Forno Elétrico Inteligente (Air Fryer) — SEL0337 Projeto Final", fontsize=8, weight="bold")
    ax.text(0.63, 0.042, titulo, fontsize=8)
    ax.text(0.63, 0.024, "EESC-USP · gerado por docs/gerar_esquematico.py", fontsize=6.5, color=CINZA)
    ax.text(0.975, 0.024, f"Folha {folha}/5", fontsize=8, ha="right")
    ax.text(0.025, 0.955, titulo, fontsize=14, weight="bold")
    if subtitulo:
        ax.text(0.025, 0.928, subtitulo, fontsize=9, color=CINZA)
    return ax


# =============================================================================
# Folha 1 — Diagrama de blocos da arquitetura
# =============================================================================
def folha_blocos(fig):
    ax = moldura(fig, "Diagrama de blocos — arquitetura dual-platform",
                 1, "Linux embarcado (alto nível) + microcontrolador com FreeRTOS (tempo real), "
                    "ligados por UART 3,3 V / JSON")
    # --- Raspberry Pi ---
    caixa(ax, 0.03, 0.30, 0.30, 0.58, "", FUNDO_RPI, AZUL)
    ax.text(0.18, 0.855, "Raspberry Pi 3B+ — Raspberry Pi OS (Linux)", ha="center", fontsize=10, weight="bold",
            color=AZUL)
    ax.text(0.18, 0.83, "serviço systemd  forno-hmi.service  (Python 3)", ha="center", fontsize=7.5, color=CINZA)
    itens = [
        ("HMI web (Flask)\npágina + API REST/JSON :8080", 0.73),
        ("Núcleo: estado, ACKs, eventos", 0.64),
        ("Thread enlace serial (RX)\nheartbeat PING 2 s · supervisor 3 s", 0.55),
        ("Registrador CSV  →  microSD\nlog_AAAAMMDD_HHMMSS.csv (fsync/10 s)", 0.46),
        ("LCD 16x2 I2C (opcional)", 0.37),
    ]
    for txt, y in itens:
        caixa(ax, 0.05, y - 0.03, 0.26, 0.06, txt, "#ffffff", AZUL, fs=8, estilo="round,pad=0.004")
    # --- ESP32 ---
    caixa(ax, 0.47, 0.30, 0.30, 0.58, "", FUNDO_ESP, LARANJA)
    ax.text(0.62, 0.855, "ESP32 DevKit — FreeRTOS (Arduino core)", ha="center", fontsize=10, weight="bold",
            color=LARANJA)
    ax.text(0.62, 0.83, "Xtensa LX6 dual-core 240 MHz · 520 KB SRAM · 4 MB flash", ha="center", fontsize=7.5,
            color=CINZA)
    tarefas = [
        ("tarefaComunicacao  (núcleo 0, prio 2)\nUART2: comandos → fila · telemetria 1 Hz", 0.73),
        ("tarefaControle  (núcleo 1, prio 4, 1 s)\nmáquina de estados + PID / liga-desliga", 0.64),
        ("tarefaSensor  (núcleo 1, prio 3, 500 ms)\nDS18B20 / MAX6675 / sensor virtual", 0.55),
        ("tarefaAquecedor  (núcleo 1, prio 5, 20 ms)\nsaída proporcional no tempo (janela 2 s)", 0.46),
        ("tarefaSinalizacao (núcleo 0, prio 1) · ISR botão\nLED de status, buzzer, parada de emergência", 0.37),
    ]
    for txt, y in tarefas:
        caixa(ax, 0.49, y - 0.03, 0.26, 0.06, txt, "#ffffff", LARANJA, fs=7.5, estilo="round,pad=0.004")
    # --- UART ---
    seta(ax, (0.335, 0.62), (0.465, 0.62), "comandos JSON\nRPi TX GPIO14 → ESP RX GPIO16", AZUL, fs=7)
    seta(ax, (0.465, 0.53), (0.335, 0.53), "telemetria 1 Hz + ACK\nESP TX GPIO17 → RPi RX GPIO15", LARANJA, fs=7)
    ax.text(0.40, 0.44, "UART 3,3 V\n115200 bps 8N1\n1 objeto JSON por linha\nGND comum", ha="center", fontsize=7.5,
            weight="bold")
    # --- Usuário ---
    caixa(ax, 0.06, 0.13, 0.22, 0.09, "Usuário\nnavegador (celular/PC) na rede local", "#f3f4f6", CINZA, fs=8)
    seta(ax, (0.17, 0.22), (0.17, 0.30), "Wi-Fi / Ethernet (HTTP)", CINZA, dupla=True, fs=7, desloc=(0.06, -0.01))
    # --- Periféricos do ESP32 ---
    perif = [
        ("Sensor de temperatura\nDS18B20 (1-Wire, GPIO4) ou\ntermopar K + MAX6675 (SPI)", 0.79, "entrada", VERDE),
        ("Chave do cesto (GPIO32)\nbotão de emergência (GPIO33, ISR)", 0.66, "entrada", VERDE),
        ("SSR zero-cross (GPIO26)\n→ resistência ~1,7 kW", 0.53, "saída", VERMELHO),
        ("MOSFET + ventoinha 12 V\n(GPIO25, PWM 25 kHz)", 0.41, "saída", VERMELHO),
        ("Buzzer (GPIO27) · LED (GPIO2)", 0.31, "saída", VERMELHO),
    ]
    for txt, y, tipo, cor in perif:
        caixa(ax, 0.82, y - 0.04, 0.155, 0.075, txt, "#ffffff", cor, fs=7, estilo="round,pad=0.004")
        if tipo == "entrada":
            seta(ax, (0.82, y), (0.77, y), "", cor)
        else:
            seta(ax, (0.77, y), (0.82, y), "", cor)
    # --- Alimentação ---
    caixa(ax, 0.38, 0.12, 0.42, 0.12,
          "Alimentação:  rede 127/220 V~ → fusível → termofusível (TCO) → SSR → resistência\n"
          "fonte AC/DC 5 V / 3 A → Raspberry Pi (5V) e ESP32 (VIN)   ·   fonte 12 V → ventoinha\n"
          "Intertravamento em HARDWARE: chave do cesto e TCO em série com a carga (produto)",
          FUNDO_POT, VERMELHO, fs=7.5)
    seta(ax, (0.59, 0.24), (0.59, 0.30), "", VERMELHO)


# =============================================================================
# Folha 2 — Sensores e atuadores do ESP32 (sub-circuitos ligados por rótulos de rede)
# =============================================================================
def _pino(d, nome, xy=(0, 0)):
    """Terminal aberto com o nome do pino do ESP32 (rótulo de rede)."""
    return d.add(elm.Dot(open=True).at(xy).label(nome, loc="left", fontsize=9, color=LARANJA))


def sc_ds18b20():
    d = schemdraw.Drawing(show=False)
    _pino(d, "GPIO4")
    d.add(elm.Line().right(1.5))
    no = d.add(elm.Dot())
    d.add(elm.Resistor(label="R6 4,7 kΩ", loc="bottom").up(2.0).at(no.center))
    d.add(elm.Vdd(label="3V3"))
    d.add(elm.Line().at(no.center).right(1.5))
    ic = d.add(elm.Ic(pins=[elm.IcPin(name="DQ", side="left", anchorname="DQ"),
                            elm.IcPin(name="VDD", side="top", anchorname="VDD"),
                            elm.IcPin(name="GND", side="bottom", anchorname="GND")],
                      edgepadW=0.9, edgepadH=0.6, leadlen=0.4, label="DS18B20", lblsize=9).anchor("DQ"))
    d.add(elm.Vdd(label="3V3").at(ic.VDD))
    d.add(elm.Ground().at(ic.GND))
    return d


def sc_max6675():
    d = schemdraw.Drawing(show=False)
    ic = d.add(elm.Ic(pins=[elm.IcPin(name="CS", side="left", anchorname="CS"),
                            elm.IcPin(name="SO", side="left", anchorname="SO"),
                            elm.IcPin(name="SCK", side="left", anchorname="SCK"),
                            elm.IcPin(name="T−", side="right", anchorname="TN"),
                            elm.IcPin(name="T+", side="right", anchorname="TP"),
                            elm.IcPin(name="VCC", side="top", anchorname="VCC"),
                            elm.IcPin(name="GND", side="bottom", anchorname="GND")],
                      edgepadW=1.8, edgepadH=0.4, pinspacing=0.9, leadlen=0.4, label="MAX6675", lblsize=9)
               .at((0, 0)))
    for anc, nome in (("SCK", "GPIO18"), ("SO", "GPIO19"), ("CS", "GPIO5")):
        a = ic.absanchors[anc]
        d.add(elm.Line().at(a).left(1.2))
        d.add(elm.Dot(open=True).label(nome, loc="left", fontsize=9, color=LARANJA))
    d.add(elm.Vdd(label="3V3").at(ic.VCC))
    d.add(elm.Ground().at(ic.GND))
    tp, tn = ic.absanchors["TP"], ic.absanchors["TN"]
    d.add(elm.Line().at(tp).right(1.6))
    d.add(elm.Line().at(tn).right(1.6))
    d.add(elm.Thermistor().at((tp[0] + 1.6, tp[1])).to((tn[0] + 1.6, tn[1])))
    d.add(elm.Label().at((tp[0] + 3.1, (tp[1] + tn[1]) / 2)).label("termopar K\n(sonda na\ncâmara)", loc="right",
                                                                  fontsize=8))
    return d


def sc_ssr():
    d = schemdraw.Drawing(show=False)
    _pino(d, "GPIO26")
    d.add(elm.Resistor(label="R1 1 kΩ").right(2.2))
    no = d.add(elm.Dot())
    q = d.add(elm.BjtNpn(circle=True).anchor("base").at(no.center).label("Q1 BC337", loc="right", fontsize=8,
                                                                       ofst=(0.2, 0)))
    d.add(elm.Resistor(label="R2\n10 kΩ", loc="bottom").at(no.center).down(2.0))
    d.add(elm.Ground())
    d.add(elm.Ground().at(q.emitter))
    d.add(elm.Line().at(q.collector).up(0.4))
    d.add(elm.LED(label="SSR-25DA\nentrada 3(+) / 4(−)\n(LED do opto interno)", loc="bottom", lblofst=0.2)
          .up(1.8).reverse())
    d.add(elm.Vdd(label="+5 V"))
    return d


def sc_ventoinha():
    d = schemdraw.Drawing(show=False)
    _pino(d, "GPIO25")
    d.add(elm.Resistor(label="R3 100 Ω").right(2.2))
    d.add(elm.Line().right(0.6))
    no = d.add(elm.Dot())
    d.add(elm.Line().right(1.2))
    q = d.add(elm.NFet(bulk=True).anchor("gate").reverse())
    d.add(elm.Label().at((q.center[0] + 0.9, q.center[1])).label("Q2 AO3400\n(nível lógico)", loc="right",
                                                                 fontsize=8))
    r4 = d.add(elm.Resistor().at(no.center).down(2.0))
    d.add(elm.Ground())
    d.add(elm.Label().at((r4.center[0] - 0.9, r4.center[1])).label("R4\n100 kΩ", loc="left", fontsize=9))
    d.add(elm.Ground().at(q.source))
    d.add(elm.Line().at(q.drain).up(0.6))
    base = d.here
    d.add(elm.Motor(label="ventoinha\n12 V DC", loc="bottom", lblofst=0.3).up(2.2))
    topo = d.here
    d.add(elm.Vdd(label="+12 V"))
    d.add(elm.Line().at(base).right(1.4))
    dio = d.add(elm.Diode().up(2.2))
    d.add(elm.Line().to(topo))
    d.add(elm.Label().at((dio.center[0] + 0.5, dio.center[1])).label("D1\n1N5819", loc="right", fontsize=9))
    return d


def sc_buzzer():
    d = schemdraw.Drawing(show=False)
    _pino(d, "GPIO27")
    d.add(elm.Resistor(label="R5 1 kΩ").right(2.2))
    q = d.add(elm.BjtNpn(circle=True).anchor("base").label("Q3 2N2222", loc="right", fontsize=8, ofst=(0.2, 0)))
    d.add(elm.Ground().at(q.emitter))
    d.add(elm.Line().at(q.collector).up(0.4))
    d.add(elm.RBox(label="BZ1 buzzer\nativo 5 V", loc="bottom", lblofst=0.2).up(1.8))
    d.add(elm.Vdd(label="+5 V"))
    return d


def sc_entradas():
    d = schemdraw.Drawing(show=False)
    for i, (pino, rot, botao, cap) in enumerate((("GPIO32", "SW1 chave do cesto\n(fechada = cesto no lugar)", False,
                                                  "C1"),
                                                 ("GPIO33", "SW2 PARADA DE EMERGÊNCIA\n(NA, interrupção)", True,
                                                  "C2"))):
        y = -i * 4.2
        _pino(d, pino, (0, y))
        d.add(elm.Line().right(1.4))
        no = d.add(elm.Dot())
        d.add(elm.Capacitor(label=f"{cap}\n100 nF", loc="bottom").at(no.center).down(1.5))
        d.add(elm.Ground())
        d.add(elm.Line().at(no.center).right(1.8))
        sw = d.add((elm.Button() if botao else elm.Switch()).right(2.4))
        d.add(elm.Label().at((sw.center[0] + 0.3, sw.center[1] - 1.1)).label(rot, fontsize=8))
        d.add(elm.Line().right(1.0))
        d.add(elm.Line().down(1.5))
        d.add(elm.Ground())
    d.add(elm.Label().at((3.0, -7.4)).label("pull-up interno (INPUT_PULLUP) no ESP32", fontsize=8, color=CINZA))
    return d


def _desenhar_em(fig, ret, desenho, titulo):
    ax = fig.add_axes(ret)
    ax.axis("off")
    desenho.draw(canvas=ax)
    ax.set_aspect("equal")
    ax.autoscale_view()
    ax.margins(0.08)
    fig.text(ret[0] + 0.005, ret[1] + ret[3] + 0.005, titulo, fontsize=9.5, weight="bold", color="#111")
    fig.add_artist(FancyBboxPatch((ret[0] - 0.005, ret[1] - 0.01), ret[2] + 0.01, ret[3] + 0.04,
                                  boxstyle="round,pad=0.002", fc="none", ec="#d1d5db", lw=0.8,
                                  transform=fig.transFigure))


def folha_controle(fig):
    moldura(fig, "Esquema elétrico — sensores e atuadores do ESP32", 2,
            "Sub-circuitos ligados ao ESP32 pelos rótulos de rede (GPIOn). Lógica de 3,3 V; GND comum a todos.")
    W, H = 0.30, 0.33
    _desenhar_em(fig, [0.03, 0.53, W, H], sc_ds18b20(), "(a) Sensor DS18B20 — 1-Wire (bancada, ≤ 125 °C)")
    _desenhar_em(fig, [0.35, 0.53, W, H], sc_max6675(), "(b) Termopar K + MAX6675 — SPI (produto, ≤ 230 °C)")
    _desenhar_em(fig, [0.67, 0.53, W, H], sc_entradas(), "(c) Entradas de segurança")
    _desenhar_em(fig, [0.03, 0.11, W, H], sc_ssr(), "(d) Acionamento do SSR (aquecedor)")
    _desenhar_em(fig, [0.35, 0.11, W, H], sc_ventoinha(), "(e) Ventoinha — PWM 25 kHz")
    _desenhar_em(fig, [0.67, 0.13, W, 0.31], sc_buzzer(), "(f) Buzzer · LED de status = GPIO2 (na placa)")


# =============================================================================
# Folha 3 — Interligação ESP32 <-> Raspberry Pi e alimentação (chicote)
# =============================================================================
def folha_interligacao(fig):
    ax = moldura(fig, "Interligação ESP32 ↔ Raspberry Pi e alimentação", 3,
                 "UART cruzada (TX→RX), GND comum, LCD I2C opcional. Fios coloridos = sugestão de cores do chicote.")

    def placa(x, y, w, titulo, pinos, cor):
        h = 0.05 * len(pinos) + 0.06
        caixa(ax, x, y - h, w, h, "", "#ffffff", cor, estilo="round,pad=0.004")
        ax.text(x + w / 2, y - 0.03, titulo, ha="center", fontsize=10, weight="bold", color=cor)
        pos = {}
        for i, (p, lado) in enumerate(pinos):
            yy = y - 0.075 - i * 0.05
            xx = x + w if lado == "dir" else x
            ax.plot([xx], [yy], "o", ms=5, color=cor)
            ax.text(xx + (-0.01 if lado == "dir" else 0.01), yy, p, ha="right" if lado == "dir" else "left",
                    va="center", fontsize=8.5, family="monospace")
            pos[p.split()[0]] = (xx, yy)
        return pos

    esp = placa(0.06, 0.86, 0.22, "ESP32 DevKit V1",
                [("GPIO16 RX2", "dir"), ("GPIO17 TX2", "dir"), ("GND", "dir"), ("3V3   (não usado)", "dir"),
                 ("VIN   (5 V)", "dir")], LARANJA)
    rpi = placa(0.50, 0.86, 0.22, "Raspberry Pi 3B+ (GPIO)",
                [("8   GPIO14 TXD", "esq"), ("10  GPIO15 RXD", "esq"), ("6   GND", "esq"), ("1   3V3", "dir"),
                 ("3   GPIO2 SDA", "dir"), ("5   GPIO3 SCL", "dir"), ("9   GND", "dir"), ("2   5V", "esq")], AZUL)
    lcd = placa(0.83, 0.71, 0.13, "LCD 16x2 I2C",
                [("VCC", "esq"), ("SDA", "esq"), ("SCL", "esq"), ("GND", "esq")], ROXO)

    def fio(a, b, cor, txt="", meio=0.5, dy=0.0):
        xm = a[0] + (b[0] - a[0]) * meio
        ax.plot([a[0], xm, xm, b[0]], [a[1], a[1], b[1], b[1]], color=cor, lw=2.2, solid_capstyle="round")
        if txt:
            ax.text(xm + 0.005, (a[1] + b[1]) / 2 + dy, txt, fontsize=7.5, color=cor, va="center")

    fio(rpi["8"], esp["GPIO16"], "#2563eb", "", 0.5)
    fio(esp["GPIO17"], rpi["10"], "#ea580c", "", 0.5)
    fio(esp["GND"], rpi["6"], "#111111", "", 0.5)
    ax.text(0.39, esp["GPIO16"][1] + 0.012, "RPi TXD → ESP32 RX2", ha="center", fontsize=8, color="#2563eb")
    ax.text(0.39, esp["GPIO17"][1] + 0.012, "ESP32 TX2 → RPi RXD", ha="center", fontsize=8, color="#ea580c")
    ax.text(0.39, esp["GND"][1] + 0.012, "GND comum (obrigatório)", ha="center", fontsize=8, color="#111")
    fio(rpi["1"], lcd["VCC"], "#dc2626", "", 0.5)
    fio(rpi["3"], lcd["SDA"], "#16a34a", "", 0.5)
    fio(rpi["5"], lcd["SCL"], "#ca8a04", "", 0.5)
    fio(rpi["9"], lcd["GND"], "#111111", "", 0.5)
    # Fonte 5 V (fios ortogonais até VIN do ESP32 e pino 2 da RPi)
    caixa(ax, 0.30, 0.20, 0.18, 0.08, "Fonte 5 V / 3 A", "#fef2f2", VERMELHO, fs=9, estilo="round,pad=0.004")
    vin, p2 = esp["VIN"], rpi["2"]
    ax.plot([vin[0], 0.33, 0.33], [vin[1], vin[1], 0.28], color="#dc2626", lw=2.2)
    ax.plot([p2[0], 0.45, 0.45], [p2[1], p2[1], 0.28], color="#dc2626", lw=2.2)
    ax.text(0.335, 0.30, "+5 V", color="#dc2626", fontsize=8, weight="bold")
    ax.text(0.455, 0.30, "+5 V", color="#dc2626", fontsize=8, weight="bold")
    ax.text(0.39, 0.175, "(GND da fonte ligado ao GND comum)", ha="center", fontsize=7.5, color=CINZA)
    # Notas
    notas = [
        "• ESP32 e Raspberry Pi usam 3,3 V nos GPIOs: ligação direta, sem conversor de nível.",
        "• RPi: raspi-config → Serial: shell NÃO, hardware SIM; acrescentar",
        "  dtoverlay=disable-bt em /boot/firmware/config.txt (PL011 em GPIO14/15).",
        "  Porta no Linux: /dev/serial0.",
        "• Não alimentar o ESP32 pelo VIN e pelo USB com fontes diferentes.",
        "• LCD PCF8574 com pull-up para 5 V: usar conversor de nível no I2C.",
        "• Alternativa de bancada: ESP32 no USB da RPi (/dev/ttyUSB0).",
    ]
    for i, n in enumerate(notas):
        ax.text(0.56, 0.36 - i * 0.034, n, fontsize=7.8, color="#374151")


# =============================================================================
# Folha 4 — Potência (referência de produto) e versão de bancada
# =============================================================================
def esquema_potencia():
    d = schemdraw.Drawing(show=False)
    d.config(unit=2.0)
    L, N = 7.0, 0.0
    d.add(elm.Dot(open=True).at((0, L)).label("L (fase)", loc="left"))
    d.add(elm.Fuse(label="F1 15 A").right(2.0))
    d.add(elm.Line().right(9.5))
    d.add(elm.Dot(open=True).at((0, N)).label("N (neutro)", loc="left"))
    d.add(elm.Line().right(11.5))
    # Ramo 1: fonte AC/DC
    x1 = 2.8
    d.add(elm.Dot().at((x1, L)))
    d.add(elm.Line().at((x1, L)).down(1.5))
    d.add(elm.RBox(label="PS1 fonte AC/DC isolada\n5 V 3 A + 12 V 1 A\n(+5 V → RPi e ESP32;\n+12 V → ventoinha DC;\nGND → GND comum)",
                   loc="bottom", lblofst=0.3).down(4.0))
    d.add(elm.Line().to((x1, N)))
    d.add(elm.Dot().at((x1, N)))
    # Ramo 2: ventoinha AC (produto)
    x2 = 8.6
    d.add(elm.Dot().at((x2, L)))
    d.add(elm.Switch(label="K1 relé ou triac\n(GPIO25 via driver)", loc="bottom", lblofst=0.2).at((x2, L))
          .down(2.6))
    d.add(elm.Motor(label="motor da\nventoinha AC", loc="bottom", lblofst=0.3).down(2.2))
    d.add(elm.Line().to((x2, N)))
    d.add(elm.Dot().at((x2, N)))
    # Ramo 3: resistência
    x3 = 11.5
    d.add(elm.Fuse(label="TCO 240 °C", loc="bottom", lblofst=0.2).at((x3, L)).down(1.6).color(VERMELHO))
    d.add(elm.Switch(label="SW1b cesto\n(contato de potência)", loc="bottom", lblofst=0.2).down(1.6))
    d.add(elm.Triac(label="SSR-25DA\n(zero-cross)", loc="bottom", lblofst=0.3).down(1.8))
    d.add(elm.Resistor(label="resistência\n~1,7 kW", loc="bottom", lblofst=0.3).down(2.0).color(VERMELHO))
    d.add(elm.Line().to((x3, N)))
    return d


def folha_potencia(fig):
    ax0 = moldura(fig, "Esquema elétrico — potência (referência de produto) e versão de bancada", 4,
                  "O lado de rede é a referência para o PRODUTO e não deve ser montado em bancada didática; "
                  "a versão de laboratório usa só baixa tensão (quadro verde).")
    ax = fig.add_axes([0.03, 0.43, 0.60, 0.47])
    ax.axis("off")
    esquema_potencia().draw(canvas=ax)
    ax.set_aspect("equal")
    ax.autoscale_view()
    ax.margins(0.05)
    caixa(ax0, 0.66, 0.46, 0.31, 0.43,
          "Camadas de proteção (defesa em profundidade)\n\n"
          "1. Hardware — independe de software:\n"
          "   · termofusível (TCO 240 °C) em série\n"
          "   · chave do cesto em série com a carga\n"
          "   · fusível F1 na fase · SSR zero-cross\n"
          "2. Firmware do ESP32 (FreeRTOS):\n"
          "   · corte por sobretemperatura (250 °C)\n"
          "   · falha de sensor (3 leituras inválidas)\n"
          "   · aquecimento ineficaz: ≥ 90 % por 2 min\n"
          "     sem subir 2 °C → FALHA\n"
          "   · Task Watchdog (5 s) · botão de emergência\n"
          "     por interrupção · intertravamento a 20 ms\n"
          "3. Linux (RPi): validação de comandos,\n"
          "   token opcional na API, supervisão do enlace",
          "#ffffff", VERMELHO, fs=7.8, alinh="left", estilo="round,pad=0.004")
    caixa(ax0, 0.03, 0.10, 0.94, 0.29, "", "#f0fdf4", VERDE, estilo="round,pad=0.004")
    ax0.text(0.045, 0.365, "Versão de bancada (recursos do laboratório SEL0337) — mesma lógica da folha 2, sem "
                           "tensão de rede", fontsize=9.5, weight="bold", color=VERDE)
    linhas = [
        ("Aquecedor", "LED vermelho + 330 Ω no GPIO26 (pisca na janela de 2 s, proporcional à potência) — ou "
                      "resistor 10 Ω/10 W em 12 V via MOSFET, encostado no DS18B20"),
        ("Ventoinha", "LED + 330 Ω no GPIO25 (brilho ∝ PWM) ou micro-ventoinha 5 V com o MOSFET Q2"),
        ("Sensor", "DS18B20 (setpoint até 110 °C) — ou firmware 'esp32dev_simulado' (sensor virtual)"),
        ("Cesto", "jumper GPIO32–GND (retirar = 'abrir o cesto'); ou compile com USAR_CHAVE_CESTO=0"),
        ("UART", "3 fios ESP32↔RPi (TX↔RX, GND) — ou cabo USB-TTL 3,3 V no PC para testar com o simulador"),
    ]
    for i, (k, v) in enumerate(linhas):
        ax0.text(0.05, 0.32 - i * 0.043, k, fontsize=8.5, weight="bold")
        ax0.text(0.14, 0.32 - i * 0.043, v, fontsize=8.5)


# =============================================================================
# Folha 5 — Pinagem e lista de materiais
# =============================================================================
PINAGEM = [
    ("ESP32", "GPIO4", "DQ do DS18B20 (1-Wire)", "entrada/saída dreno aberto", "pull-up externo 4,7 kΩ"),
    ("ESP32", "GPIO18/19/5", "SCK / SO / CS do MAX6675", "SPI por software", "opção termopar K"),
    ("ESP32", "GPIO26", "entrada do SSR (via Q1)", "saída digital", "janela 2 s, passo 20 ms"),
    ("ESP32", "GPIO25", "gate do MOSFET da ventoinha", "PWM LEDC 25 kHz, 10 bits", "0–100 %"),
    ("ESP32", "GPIO27", "buzzer (via Q3)", "saída digital", "bipes de evento"),
    ("ESP32", "GPIO32", "chave do cesto", "entrada, pull-up interno", "LOW = cesto fechado"),
    ("ESP32", "GPIO33", "botão de emergência", "entrada + interrupção", "borda de descida, debounce 300 ms"),
    ("ESP32", "GPIO2", "LED de status (placa)", "saída digital", "padrão por estado"),
    ("ESP32", "GPIO16 / GPIO17", "UART2 RX / TX", "115200 8N1", "↔ RPi GPIO14 / GPIO15"),
    ("RPi", "pino 8 / 10", "GPIO14 TXD / GPIO15 RXD", "UART (PL011 c/ disable-bt)", "/dev/serial0"),
    ("RPi", "pino 3 / 5", "GPIO2 SDA / GPIO3 SCL", "I2C-1", "LCD PCF8574 (opcional)"),
    ("RPi", "pino 6", "GND", "—", "GND comum com o ESP32"),
]
BOM = [
    ("1", "Raspberry Pi 3B+ + microSD 16 GB", "Linux embarcado (HMI, logs)"),
    ("1", "ESP32 DevKit V1 (ESP32-WROOM-32)", "tempo real (FreeRTOS)"),
    ("1", "DS18B20 (TO-92 ou sonda inox)", "temperatura até 125 °C (bancada)"),
    ("1*", "MAX6675 + termopar tipo K", "temperatura até 230 °C (produto)"),
    ("1", "SSR-25DA (entrada 3–32 Vcc, zero-cross)", "aciona a resistência"),
    ("1", "AO3400 ou IRLZ44N (MOSFET nível lógico)", "PWM da ventoinha"),
    ("2", "BC337 / 2N2222", "drivers do SSR e do buzzer"),
    ("1", "1N5819", "roda-livre da ventoinha"),
    ("—", "Resistores 4,7 k, 1 k (×2), 100 Ω, 100 k, 330 Ω", "polarização/limitação"),
    ("2", "Capacitores 100 nF", "filtro das entradas"),
    ("1+1", "Microchave (cesto) + botão NA (emergência)", "intertravamentos"),
    ("1", "Buzzer ativo 5 V · LCD 16x2 I2C (opcional)", "sinalização / HMI local"),
    ("1", "Fonte 5 V 3 A (+12 V 1 A p/ ventoinha DC)", "alimentação"),
    ("1*", "Fusível 15 A + TCO 240 °C + resistência", "somente produto"),
]


def folha_tabelas(fig):
    ax = moldura(fig, "Pinagem e lista de materiais", 5)
    ax.text(0.03, 0.89, "Mapa de pinos", fontsize=11, weight="bold")
    t1 = ax.table(cellText=[list(r) for r in PINAGEM],
                  colLabels=["placa", "pino", "função", "tipo de interface", "observação"],
                  colWidths=[0.06, 0.12, 0.23, 0.2, 0.33], cellLoc="left", colLoc="left",
                  bbox=[0.03, 0.47, 0.94, 0.40])
    t1.auto_set_font_size(False)
    t1.set_fontsize(8)
    ax.text(0.03, 0.43, "Lista de materiais (protótipo)", fontsize=11, weight="bold")
    t2 = ax.table(cellText=[list(r) for r in BOM], colLabels=["qtd", "componente", "função"],
                  colWidths=[0.06, 0.45, 0.43], cellLoc="left", colLoc="left", bbox=[0.03, 0.09, 0.94, 0.32])
    t2.auto_set_font_size(False)
    t2.set_fontsize(8)
    for t in (t1, t2):
        for (r, _c), cel in t.get_celld().items():
            cel.set_edgecolor("#d1d5db")
            if r == 0:
                cel.set_facecolor("#f3f4f6")
                cel.set_text_props(weight="bold")
    ax.text(0.03, 0.075, "* itens marcados com asterisco: somente na versão de produto / faixa completa de "
                         "temperatura.", fontsize=7.5, color=CINZA)


def main():
    folhas = [folha_blocos, folha_controle, folha_interligacao, folha_potencia, folha_tabelas]
    nomes_png = ["arquitetura_blocos.png", "esquema_controle.png", "esquema_interligacao.png",
                 "esquema_potencia.png", "pinagem_bom.png"]
    with PdfPages(AQUI / "esquematico.pdf") as pdf:
        for f, png in zip(folhas, nomes_png):
            fig = plt.figure(figsize=A4)
            f(fig)
            pdf.savefig(fig)
            fig.savefig(IMG / png, dpi=110)
            plt.close(fig)
    print("gerado:", AQUI / "esquematico.pdf")


if __name__ == "__main__":
    main()
