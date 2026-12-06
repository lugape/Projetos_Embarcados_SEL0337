"""Teste de integração: software da RPi + simulador SIL do ESP32 via pseudo-terminal.

Executa um ciclo curto e acelerado (x40). Pulado se o simulador não estiver
compilado (make -C src/esp32_firmware/pc sil).
"""
import os
import subprocess
import time
from pathlib import Path

import pytest

from forno_hmi.enlace_serial import EnlaceSerial, esperar
from forno_hmi.nucleo import Nucleo
from forno_hmi.registrador import RegistradorCSV

SIL = Path(__file__).resolve().parents[2] / "esp32_firmware" / "pc" / "sil_forno"


@pytest.mark.skipif(not SIL.exists(), reason="simulador SIL não compilado")
def test_ciclo_completo_via_serial(tmp_path):
    porta = str(tmp_path / "tty")
    sim = subprocess.Popen([str(SIL), "--link", porta, "--velocidade", "40", "--sem-alimento"],
                           stderr=subprocess.PIPE, text=True)
    try:
        assert esperar(lambda: os.path.exists(porta), 5)
        n = Nucleo(RegistradorCSV(tmp_path / "logs"))
        enlace = EnlaceSerial(porta, 115200, n.ao_receber, n.ao_mudar_conexao)
        n.enlace = enlace
        enlace.start()
        assert esperar(lambda: n.esp32_online, 5), "sem telemetria do simulador"

        # Recusas do controlador chegam como ACK com erro:
        assert n.enviar_comando("RESUME") == {"ok": False, "erro": "estado_invalido"}
        assert n.enviar_comando("START", temp_target=120, tempo_min=1) == {"ok": True, "erro": None}
        assert esperar(lambda: n.telemetria.get("estado") == "COZINHANDO", 30)
        assert n.enviar_comando("SET", temp_target=125)["ok"]
        assert esperar(lambda: n.telemetria.get("estado") == "OCIOSO", 60)
        time.sleep(0.2)
        enlace.parar()

        logs = list((tmp_path / "logs").glob("log_*.csv"))
        assert len(logs) == 1
        conteudo = logs[0].read_text().splitlines()
        assert conteudo[0].startswith("data_hora,t_esp32_ms,seq,estado,temp_atual_c")
        estados = {l.split(",")[3] for l in conteudo[1:]}
        assert {"PREAQUECENDO", "COZINHANDO", "RESFRIANDO", "OCIOSO"} <= estados
        assert n.registrador.perdas_seq == 0
    finally:
        sim.terminate()
        sim.wait(5)
