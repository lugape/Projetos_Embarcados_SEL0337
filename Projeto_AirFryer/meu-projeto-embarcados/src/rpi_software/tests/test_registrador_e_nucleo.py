import csv
import json
import threading
import time
from datetime import datetime, timedelta

from forno_hmi.nucleo import Nucleo
from forno_hmi.registrador import COLUNAS, RegistradorCSV


def tel(estado, seq, temp=25.0):
    return {"temp_atual": temp, "setpoint": 200.0, "status_heater": 1, "fan_speed": 80, "estado": estado,
            "potencia": 50.0, "tempo_restante_s": 60, "tempo_total_s": 900, "cesto": 1, "falha": "",
            "modo": "PID", "link": 1, "seq": seq, "t_ms": seq * 1000}


def test_sessao_abre_e_fecha_com_o_ciclo(tmp_path):
    r = RegistradorCSV(tmp_path, fsync_a_cada=2)
    t0 = datetime(2026, 12, 5, 10, 0, 0)
    r.registrar(tel("OCIOSO", 1), t0)                      # parado: não grava
    assert r.listar() == []
    estados = ["PREAQUECENDO", "COZINHANDO", "COZINHANDO", "RESFRIANDO", "OCIOSO"]
    for i, e in enumerate(estados):
        r.registrar(tel(e, i + 2, 100 + i), t0 + timedelta(seconds=i + 1))
    r.registrar(tel("OCIOSO", 9), t0 + timedelta(seconds=9))  # depois de fechar: não grava
    arquivos = r.listar()
    assert [a["nome"] for a in arquivos] == ["log_20261205_100001.csv"]
    with open(tmp_path / arquivos[0]["nome"], newline="") as f:
        linhas = list(csv.reader(f))
    assert linhas[0] == COLUNAS
    assert [l[3] for l in linhas[1:]] == estados
    assert linhas[1][4] == "100"
    assert r.perdas_seq == 2  # seq 6 -> 9: perdeu 7 e 8


class EnlaceFalso:
    """Simula o ESP32: responde ACK a cada comando, numa thread separada."""

    def __init__(self, nucleo, recusar=None):
        self.nucleo, self.recusar, self.enviados = nucleo, recusar or {}, []
        self.conectado = True

    def enviar(self, msg):
        self.enviados.append(msg)
        nome = msg["comando"]
        resp = {"ack": nome, "ok": nome not in self.recusar}
        if nome in self.recusar:
            resp["erro"] = self.recusar[nome]
        threading.Timer(0.05, self.nucleo.ao_receber, args=(json.loads(json.dumps(resp)),)).start()
        return True


def test_comando_espera_ack(tmp_path):
    n = Nucleo(RegistradorCSV(tmp_path))
    n.enlace = EnlaceFalso(n, recusar={"RESUME": "estado_invalido"})
    assert n.enviar_comando("START", temp_target=200, tempo_min=15) == {"ok": True, "erro": None}
    assert n.enlace.enviados[-1] == {"comando": "START", "temp_target": 200.0, "tempo_min": 15}
    assert n.enviar_comando("RESUME") == {"ok": False, "erro": "estado_invalido"}
    r = n.enviar_comando("START", temp_target=999, tempo_min=1)
    assert r["ok"] is False and r["erro"] == "parametro_invalido"


def test_timeout_sem_ack(tmp_path):
    n = Nucleo(RegistradorCSV(tmp_path))

    class Mudo:
        conectado = True

        def enviar(self, msg):
            return True

    n.enlace = Mudo()
    t = time.monotonic()
    assert n.enviar_comando("STOP", timeout=0.3)["erro"] == "timeout"
    assert time.monotonic() - t < 1.0


def test_telemetria_atualiza_estado_e_log(tmp_path):
    n = Nucleo(RegistradorCSV(tmp_path))
    n.ao_receber(tel("OCIOSO", 1))
    n.ao_receber(tel("PREAQUECENDO", 2, 30))
    snap = n.instantaneo()
    assert snap["esp32_online"] is True
    assert snap["telemetria"]["estado"] == "PREAQUECENDO"
    assert len(snap["historico"]) == 2
    assert any("OCIOSO → PREAQUECENDO" in e[1] for e in snap["eventos"])
    assert snap["sessao_log"].startswith("log_")
