#!/usr/bin/env python3
"""Ilustração técnica (Parte 1): arquitetura interna da BlitzWolf BW-AF1,
elaborada pelo grupo a partir dos teardowns citados no README.
Uso: python3 docs/gerar_figura_produto.py  ->  docs/img/produto_bw_af1_arquitetura.png
"""
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import FancyArrowPatch, FancyBboxPatch  # noqa: E402

SAIDA = Path(__file__).parent / "img" / "produto_bw_af1_arquitetura.png"


def caixa(ax, x, y, w, h, txt, fc="#fff", ec="#374151", ls="-", fs=8.5, peso="normal"):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.006", fc=fc, ec=ec, lw=1.2, ls=ls))
    ax.text(x + w / 2, y + h / 2, txt, ha="center", va="center", fontsize=fs, weight=peso, linespacing=1.3)


def seta(ax, a, b, txt="", cor="#374151", dupla=False, ls="-", dx=0.0, dy=0.012):
    ax.add_patch(FancyArrowPatch(a, b, arrowstyle="<|-|>" if dupla else "-|>", mutation_scale=10, color=cor,
                                 lw=1.2, ls=ls))
    if txt:
        ax.text((a[0] + b[0]) / 2 + dx, (a[1] + b[1]) / 2 + dy, txt, ha="center", va="bottom", fontsize=7.5,
                color=cor, bbox=dict(fc="white", ec="none", pad=0.5))


fig = plt.figure(figsize=(11, 6.2))
ax = fig.add_axes([0, 0, 1, 1])
ax.set_xlim(0, 1)
ax.set_ylim(0, 1)
ax.axis("off")
ax.text(0.02, 0.955, "BlitzWolf BW-AF1 — arquitetura interna (ilustração do grupo a partir dos teardowns)",
        fontsize=12, weight="bold")
ax.text(0.02, 0.92, "Contorno contínuo = observado nas fontes · contorno tracejado = inferido (não confirmado)",
        fontsize=8.5, color="#6b7280")

# Placa de controle (tampa superior)
ax.add_patch(FancyBboxPatch((0.30, 0.43), 0.44, 0.44, boxstyle="round,pad=0.006", fc="#fff7ed", ec="#c2410c",
                            lw=1.4))
ax.text(0.52, 0.845, "Placa de controle (tampa superior, presa por 3 travas)", ha="center", fontsize=9,
        weight="bold", color="#c2410c")
caixa(ax, 0.33, 0.62, 0.17, 0.17, "MCU principal\n(sem marcação —\n\"TuyaMCU\")\ncontrole do aparelho")
caixa(ax, 0.55, 0.62, 0.17, 0.17, "Módulo Wi-Fi\nTuya TYWE3S\nESP8266 (Tensilica L106)\n+ flash SPI 1–2 MB",
      fc="#eef2ff", ec="#1d4ed8")
seta(ax, (0.50, 0.705), (0.55, 0.705), "UART\nTuyaMCU", "#1d4ed8", dupla=True, dy=0.02)
caixa(ax, 0.33, 0.46, 0.17, 0.11, "Display LCD + botões\nde toque (controlador\nI2C encapsulado)")
caixa(ax, 0.55, 0.46, 0.17, 0.11, "Buzzer", fc="#fff")
seta(ax, (0.415, 0.62), (0.415, 0.57), "I2C", dupla=True, dx=0.02, dy=-0.01)
seta(ax, (0.47, 0.62), (0.58, 0.57), "GPIO", dx=0.0, dy=-0.005)

# Nuvem / app
caixa(ax, 0.80, 0.66, 0.18, 0.13, "Nuvem Tuya\napp BlitzWolf / Tuya Smart\n(smartphone)", fc="#f3f4f6",
      ec="#6b7280")
seta(ax, (0.72, 0.725), (0.80, 0.725), "Wi-Fi 2,4 GHz\n802.11 b/g/n", "#1d4ed8", dupla=True, dy=0.02)

# Placa base (potência)
ax.add_patch(FancyBboxPatch((0.04, 0.06), 0.66, 0.29, boxstyle="round,pad=0.006", fc="#fef2f2", ec="#b91c1c",
                            lw=1.4))
ax.text(0.37, 0.325, "Placa base (potência) — ligada à placa de controle por cabo branco", ha="center",
        fontsize=9, weight="bold", color="#b91c1c")
caixa(ax, 0.06, 0.09, 0.17, 0.19, "Entrada de rede\nvaristor, capacitor,\nresistor-fusível, filtros")
caixa(ax, 0.26, 0.09, 0.15, 0.19, "Fonte de baixa\ntensão (tipo não\ndescrito)", ls="--")
caixa(ax, 0.44, 0.19, 0.22, 0.085, "Relé HEAT")
caixa(ax, 0.44, 0.085, 0.22, 0.085, "Relé FAN")
seta(ax, (0.23, 0.185), (0.26, 0.185))
seta(ax, (0.335, 0.28), (0.38, 0.43), "alimentação\nlógica", dx=-0.035)
seta(ax, (0.62, 0.43), (0.62, 0.275), "comando dos relés\n(pelo MCU)", "#c2410c", dx=0.07, dy=0.0)

# Cargas e sensores
caixa(ax, 0.76, 0.19, 0.21, 0.09, "Resistência de aquecimento\n(convecção, \"ar quente\")", fc="#fff",
      ec="#b91c1c")
caixa(ax, 0.76, 0.08, 0.21, 0.09, "Motor da ventoinha 230 V CA", fc="#fff", ec="#b91c1c")
seta(ax, (0.66, 0.2325), (0.76, 0.2325), "", "#b91c1c")
seta(ax, (0.66, 0.1275), (0.76, 0.1275), "", "#b91c1c")
caixa(ax, 0.04, 0.62, 0.21, 0.12, "Sensor de temperatura da\ncâmara (tipo não identificado;\nNTC é o usual na categoria)",
      ls="--")
seta(ax, (0.25, 0.68), (0.33, 0.68), "ADC?", ls="--", dy=0.012)
caixa(ax, 0.04, 0.44, 0.21, 0.12, "Detecção do cesto\n(retirar o cesto pausa o\npreparo; chave não descrita)",
      ls="--")
seta(ax, (0.25, 0.50), (0.33, 0.64), "GPIO?", ls="--", dx=-0.02, dy=0.0)

ax.text(0.98, 0.015, "Fontes: blakadder.com; Elektroda.com (p.kaczmarek2); datasheet Tuya TYWE3S",
        ha="right", fontsize=7, color="#6b7280")
fig.savefig(SAIDA, dpi=130)
print("gerado:", SAIDA)
