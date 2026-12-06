"""Registro persistente da telemetria em CSV (cartão microSD da Raspberry Pi).

Um arquivo por ciclo de preparo ("sessão"): abre quando o forno sai de OCIOSO
e fecha quando volta a OCIOSO. Nome: log_AAAAMMDD_HHMMSS.csv.

Compromisso entre desgaste do cartão e perda de dados: `flush()` a cada linha
(dados vão ao kernel) e `os.fsync()` a cada N linhas e ao fechar a sessão
(dados vão fisicamente ao microSD). Em queda de energia perde-se no máximo
N segundos de telemetria.
"""
from __future__ import annotations

import csv
import logging
import os
import threading
from datetime import datetime
from pathlib import Path
from typing import Any, Dict, List, Optional

from . import protocolo

log = logging.getLogger("forno.csv")

COLUNAS = [
    "data_hora",
    "t_esp32_ms",
    "seq",
    "estado",
    "temp_atual_c",
    "setpoint_c",
    "potencia_pct",
    "status_heater",
    "fan_speed_pct",
    "tempo_restante_s",
    "tempo_total_s",
    "cesto",
    "link",
    "modo",
    "falha",
]

MAPA = {
    "t_esp32_ms": "t_ms",
    "temp_atual_c": "temp_atual",
    "setpoint_c": "setpoint",
    "potencia_pct": "potencia",
    "fan_speed_pct": "fan_speed",
}


class RegistradorCSV:
    def __init__(self, diretorio: str | os.PathLike, fsync_a_cada: int = 10) -> None:
        self.dir = Path(diretorio).expanduser()
        self.dir.mkdir(parents=True, exist_ok=True)
        self.fsync_a_cada = max(1, fsync_a_cada)
        self._trava = threading.Lock()
        self._arquivo = None
        self._escritor = None
        self._linhas = 0
        self.arquivo_atual: Optional[Path] = None
        self.perdas_seq = 0
        self._ultimo_seq: Optional[int] = None

    # -------------------------------------------------------------------
    def registrar(self, tel: Dict[str, Any], agora: Optional[datetime] = None) -> None:
        """Chamado a cada telemetria recebida (1 Hz)."""
        agora = agora or datetime.now()
        estado = tel.get("estado", "")
        with self._trava:
            seq = tel.get("seq")
            if isinstance(seq, int):
                if self._ultimo_seq is not None and seq > self._ultimo_seq + 1:
                    self.perdas_seq += seq - self._ultimo_seq - 1
                self._ultimo_seq = seq

            if self._arquivo is None and estado in protocolo.ESTADOS_ATIVOS:
                self._abrir(agora)
            if self._arquivo is None:
                return
            linha = [agora.isoformat(timespec="milliseconds")]
            for col in COLUNAS[1:]:
                v = tel.get(MAPA.get(col, col), "")
                linha.append(v)
            self._escritor.writerow(linha)
            self._arquivo.flush()
            self._linhas += 1
            if self._linhas % self.fsync_a_cada == 0:
                os.fsync(self._arquivo.fileno())
            if estado == "OCIOSO":
                self._fechar()

    def fechar(self) -> None:
        with self._trava:
            self._fechar()

    def listar(self) -> List[Dict[str, Any]]:
        arquivos = sorted(self.dir.glob("log_*.csv"), reverse=True)
        return [
            {"nome": p.name, "bytes": p.stat().st_size,
             "modificado": datetime.fromtimestamp(p.stat().st_mtime).isoformat(timespec="seconds")}
            for p in arquivos
        ]

    # -------------------------------------------------------------------
    def _abrir(self, agora: datetime) -> None:
        nome = self.dir / f"log_{agora:%Y%m%d_%H%M%S}.csv"
        self._arquivo = open(nome, "w", newline="", encoding="utf-8")
        self._escritor = csv.writer(self._arquivo)
        self._escritor.writerow(COLUNAS)
        self._linhas = 0
        self.arquivo_atual = nome
        log.info("sessão de log aberta: %s", nome)

    def _fechar(self) -> None:
        if self._arquivo is None:
            return
        try:
            self._arquivo.flush()
            os.fsync(self._arquivo.fileno())
        finally:
            self._arquivo.close()
            log.info("sessão de log fechada: %s (%d linhas)", self.arquivo_atual, self._linhas)
            self._arquivo = None
            self._escritor = None
