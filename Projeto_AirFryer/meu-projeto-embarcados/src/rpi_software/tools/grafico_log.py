#!/usr/bin/env python3
"""Gera o gráfico de um log CSV do forno e calcula métricas de desempenho.

Uso: grafico_log.py data/log_temperatura.csv -o docs/img/resultado_log.png
Requer matplotlib (pip install matplotlib).
"""
import argparse
import csv
import math
from datetime import datetime

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

CORES_ESTADO = {
    "PREAQUECENDO": "#fde68a", "COZINHANDO": "#fed7aa", "PAUSADO": "#bfdbfe",
    "RESFRIANDO": "#cffafe", "FALHA": "#fecaca", "OCIOSO": "#f3f4f6",
}


def ler(caminho):
    with open(caminho, newline="", encoding="utf-8") as f:
        linhas = list(csv.DictReader(f))
    t0 = datetime.fromisoformat(linhas[0]["data_hora"])
    for r in linhas:
        r["t"] = (datetime.fromisoformat(r["data_hora"]) - t0).total_seconds() / 60.0
        for k in ("temp_atual_c", "setpoint_c", "potencia_pct", "fan_speed_pct", "tempo_restante_s"):
            r[k] = float(r[k])
    return linhas


def metricas(linhas):
    m = {}
    cozinhando = [r for r in linhas if r["estado"] == "COZINHANDO"]
    preaq = [r for r in linhas if r["estado"] == "PREAQUECENDO"]
    if preaq:
        m["preaquecimento_s"] = (preaq[-1]["t"] - preaq[0]["t"]) * 60 + 1
    if cozinhando:
        sp = cozinhando[0]["setpoint_c"]
        m["setpoint_c"] = sp
        m["max_cozimento_c"] = max(r["temp_atual_c"] for r in cozinhando)
        m["sobressinal_c"] = max(0.0, m["max_cozimento_c"] - sp)
        # regime: ignora os 2 primeiros minutos de cozimento e 90 s após cada pausa
        t_ini = cozinhando[0]["t"] + 2.0
        pausas = [r["t"] for r in linhas if r["estado"] == "PAUSADO"]
        regime = [r for r in cozinhando if r["t"] >= t_ini and not any(0 <= r["t"] - p <= 1.5 for p in pausas)]
        if regime:
            erros = [r["temp_atual_c"] - sp for r in regime]
            m["erro_rms_regime_c"] = math.sqrt(sum(e * e for e in erros) / len(erros))
            m["erro_max_regime_c"] = max(abs(e) for e in erros)
            m["potencia_media_regime_pct"] = sum(r["potencia_pct"] for r in regime) / len(regime)
        if pausas:
            depois = [r for r in linhas if r["t"] > max(pausas)]
            m["min_apos_pausa_c"] = min(r["temp_atual_c"] for r in depois[:30]) if depois else None
            rec = next((r["t"] for r in depois if r["temp_atual_c"] >= sp - 2), None)
            m["recuperacao_pos_pausa_s"] = (rec - max(pausas)) * 60 if rec else None
    m["amostras"] = len(linhas)
    seqs = [int(r["seq"]) for r in linhas if r["seq"]]
    m["perdas_de_pacote"] = sum(b - a - 1 for a, b in zip(seqs, seqs[1:]) if b > a + 1)
    m["duracao_min"] = linhas[-1]["t"]
    return m


def grafico(linhas, saida, titulo):
    t = [r["t"] for r in linhas]
    fig, (ax, ax2) = plt.subplots(2, 1, figsize=(10, 6), sharex=True, gridspec_kw={"height_ratios": [3, 1.2]})
    ini = 0
    for i in range(1, len(linhas) + 1):
        if i == len(linhas) or linhas[i]["estado"] != linhas[ini]["estado"]:
            e = linhas[ini]["estado"]
            fim = t[i] if i < len(linhas) else t[-1]
            for a in (ax, ax2):
                a.axvspan(t[ini], fim, color=CORES_ESTADO.get(e, "#eee"), alpha=0.6, lw=0)
            if fim - t[ini] > 0.6:
                ax.text((t[ini] + fim) / 2, 8, e.capitalize(), ha="center", fontsize=8, color="#555")
            ini = i
    ax.plot(t, [r["temp_atual_c"] for r in linhas], color="#c2410c", lw=1.6, label="temperatura medida")
    ax.plot(t, [r["setpoint_c"] if r["setpoint_c"] > 0 else float("nan") for r in linhas], "--",
            color="#1d4ed8", lw=1.2, label="setpoint")
    ax.set_ylabel("°C")
    ax.set_ylim(0, max(r["temp_atual_c"] for r in linhas) * 1.12)
    ax.legend(loc="lower right", bbox_to_anchor=(0.66, 0.06), frameon=False)
    ax.set_title(titulo, fontsize=11)
    ax.grid(alpha=0.25)
    ax2.plot(t, [r["potencia_pct"] for r in linhas], color="#9a3412", lw=1, label="potência do aquecedor")
    ax2.plot(t, [r["fan_speed_pct"] for r in linhas], color="#0f766e", lw=1, label="ventoinha")
    ax2.set_ylabel("%")
    ax2.set_ylim(-5, 110)
    ax2.set_xlabel("tempo (min)")
    ax2.legend(loc="lower left", bbox_to_anchor=(0.2, 0.04), frameon=False, fontsize=8, ncol=2)
    ax2.grid(alpha=0.25)
    for a in (ax, ax2):
        a.spines[["top", "right"]].set_visible(False)
    fig.tight_layout()
    fig.savefig(saida, dpi=140)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("csv")
    p.add_argument("-o", "--saida", default="grafico_log.png")
    p.add_argument("--titulo", default="Log do forno")
    a = p.parse_args()
    linhas = ler(a.csv)
    grafico(linhas, a.saida, a.titulo)
    for k, v in metricas(linhas).items():
        print(f"{k:28s} {v:.2f}" if isinstance(v, float) else f"{k:28s} {v}")


if __name__ == "__main__":
    main()
