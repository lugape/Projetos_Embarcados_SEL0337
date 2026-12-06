"""HMI web (Flask): página única + API REST/JSON.

  GET  /                 página da HMI (sem dependências externas/CDN: funciona offline)
  GET  /api/estado       telemetria, enlace, eventos e histórico (?desde=<epoch>)
  POST /api/comando      {"comando":"START","temp_target":200,"tempo_min":15} etc.
  GET  /api/logs         lista dos CSV gravados no microSD
  GET  /api/logs/<nome>  download de um CSV

Segurança mínima: se a variável de ambiente FORNO_TOKEN estiver definida, todo
POST exige o cabeçalho X-Token com o mesmo valor (comparação em tempo
constante). Sem isso, qualquer dispositivo da rede local poderia ligar o forno
— exatamente o tipo de falha discutida na Parte 1 (CVE-2020-28593).
"""
from __future__ import annotations

import hmac
import os
import re
from pathlib import Path

from flask import Flask, abort, jsonify, render_template, request, send_from_directory

from . import __version__, protocolo

COMANDOS_HMI = ("START", "STOP", "PAUSE", "RESUME", "SET", "RESET", "CONFIG", "STATUS")
NOME_LOG = re.compile(r"^log_\d{8}_\d{6}\.csv$")


def criar_app(nucleo, token: str | None = None, temp_max_ui: float = 230.0) -> Flask:
    base = Path(__file__).parent
    app = Flask(__name__, template_folder=str(base / "templates"), static_folder=str(base / "static"))
    token = token if token is not None else os.environ.get("FORNO_TOKEN") or None

    @app.get("/")
    def pagina():
        return render_template("index.html", versao=__version__, temp_max=temp_max_ui,
                               exige_token=bool(token))

    @app.get("/api/estado")
    def estado():
        try:
            desde = float(request.args.get("desde", 0))
        except ValueError:
            desde = 0.0
        return jsonify(nucleo.instantaneo(desde))

    @app.post("/api/comando")
    def comando():
        if token and not hmac.compare_digest(request.headers.get("X-Token", ""), token):
            return jsonify({"ok": False, "erro": "nao_autorizado"}), 401
        dados = request.get_json(silent=True) or {}
        nome = str(dados.pop("comando", "")).upper()
        if nome not in COMANDOS_HMI:
            return jsonify({"ok": False, "erro": "comando_desconhecido"}), 400
        r = nucleo.enviar_comando(nome, **dados)
        r["descricao"] = protocolo.DESCRICAO_ERROS.get(r.get("erro") or "", "")
        if r["ok"]:
            codigo = 200
        elif r.get("erro") == "parametro_invalido":
            codigo = 400
        elif r.get("erro") in ("timeout", "sem_conexao"):
            codigo = 504
        else:
            codigo = 409  # recusado pelo controlador (estado, faixa, cesto...)
        return jsonify(r), codigo

    @app.get("/api/logs")
    def logs():
        return jsonify(nucleo.registrador.listar())

    @app.get("/api/logs/<nome>")
    def baixar_log(nome: str):
        if not NOME_LOG.match(nome):
            abort(404)
        return send_from_directory(nucleo.registrador.dir, nome, as_attachment=True, mimetype="text/csv")

    return app
