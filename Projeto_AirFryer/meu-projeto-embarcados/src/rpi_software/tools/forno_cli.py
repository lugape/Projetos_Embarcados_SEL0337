#!/usr/bin/env python3
"""Cliente de linha de comando da HMI (usa a API HTTP; só biblioteca padrão).

Exemplos:
  forno_cli.py estado
  forno_cli.py start --temp 200 --tempo 15
  forno_cli.py set --temp 190
  forno_cli.py pause | resume | stop | reset
  forno_cli.py config --modo LIGA_DESLIGA --histerese 3
  forno_cli.py espera --estado OCIOSO --timeout 3000
"""
import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.request


def chamar(base, caminho, corpo=None, token=None):
    dados = json.dumps(corpo).encode() if corpo is not None else None
    req = urllib.request.Request(base + caminho, data=dados, method="POST" if dados else "GET")
    req.add_header("Content-Type", "application/json")
    if token:
        req.add_header("X-Token", token)
    try:
        with urllib.request.urlopen(req, timeout=5) as r:
            return r.status, json.loads(r.read())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--url", default="http://127.0.0.1:8080")
    p.add_argument("--token", default=os.environ.get("FORNO_TOKEN"))
    sub = p.add_subparsers(dest="acao", required=True)
    sub.add_parser("estado")
    for nome in ("start", "set"):
        s = sub.add_parser(nome)
        s.add_argument("--temp", type=float, required=(nome == "start"))
        s.add_argument("--tempo", type=int, required=(nome == "start"))
    for nome in ("pause", "resume", "stop", "reset", "status"):
        sub.add_parser(nome)
    c = sub.add_parser("config")
    c.add_argument("--modo", choices=["PID", "LIGA_DESLIGA"])
    for k in ("kp", "ki", "kd", "histerese", "ventoinha"):
        c.add_argument("--" + k, type=float)
    w = sub.add_parser("espera", help="espera a telemetria chegar a um estado")
    w.add_argument("--estado", required=True)
    w.add_argument("--timeout", type=float, default=60)
    a = p.parse_args()

    if a.acao == "estado":
        _, j = chamar(a.url, "/api/estado?desde=1e12")
        print(json.dumps({k: j[k] for k in ("telemetria", "esp32_online", "sessao_log")}, indent=2,
                         ensure_ascii=False))
        return 0
    if a.acao == "espera":
        limite = time.time() + a.timeout
        while time.time() < limite:
            _, j = chamar(a.url, "/api/estado?desde=1e12")
            if j.get("telemetria", {}).get("estado") == a.estado:
                return 0
            time.sleep(1)
        print("timeout esperando", a.estado, file=sys.stderr)
        return 1
    corpo = {"comando": a.acao.upper()}
    if a.acao in ("start", "set"):
        if a.temp is not None:
            corpo["temp_target"] = a.temp
        if a.tempo is not None:
            corpo["tempo_min"] = a.tempo
    if a.acao == "config":
        for k in ("modo", "kp", "ki", "kd", "histerese", "ventoinha"):
            if getattr(a, k) is not None:
                corpo[k] = getattr(a, k)
    st, j = chamar(a.url, "/api/comando", corpo, a.token)
    print(st, json.dumps(j, ensure_ascii=False))
    return 0 if j.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
