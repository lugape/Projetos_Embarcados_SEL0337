"""Núcleo da aplicação na Raspberry Pi: estado do sistema, correlação de
comandos/ACKs, heartbeat e supervisão do enlace.

Threads envolvidas:
  * enlace-serial  -> chama Nucleo.ao_receber() para cada mensagem do ESP32
  * heartbeat      -> envia {"comando":"PING"} a cada 2 s
  * supervisor     -> marca o ESP32 como offline se a telemetria parar (> 3 s)
  * servidor web   -> chama Nucleo.enviar_comando() (bloqueia até o ACK)
"""
from __future__ import annotations

import collections
import logging
import threading
import time
from datetime import datetime
from typing import Any, Deque, Dict, List, Optional, Tuple

from . import protocolo
from .registrador import RegistradorCSV

log = logging.getLogger("forno.nucleo")

PERIODO_HEARTBEAT_S = 2.0
TIMEOUT_TELEMETRIA_S = 3.0
TIMEOUT_ACK_S = 1.5


class _Pendente:
    __slots__ = ("nome", "evento", "resposta")

    def __init__(self, nome: str) -> None:
        self.nome = nome
        self.evento = threading.Event()
        self.resposta: Optional[Dict[str, Any]] = None


class Nucleo:
    def __init__(self, registrador: RegistradorCSV, historico_max: int = 3600) -> None:
        self.registrador = registrador
        self.enlace = None  # definido depois (EnlaceSerial)
        self._trava = threading.Lock()
        self.telemetria: Dict[str, Any] = {}
        self.telemetria_em: Optional[float] = None  # time.monotonic()
        self.esp32_online = False
        self.porta_aberta = False
        self.historico: Deque[Tuple[float, float, float, float, str]] = collections.deque(maxlen=historico_max)
        self.eventos: Deque[Tuple[str, str]] = collections.deque(maxlen=100)
        self._pendentes: Deque[_Pendente] = collections.deque()
        self._parar = threading.Event()
        self._threads: List[threading.Thread] = []

    # ------------------------------------------------------------ eventos
    def evento(self, texto: str, nivel: int = logging.INFO) -> None:
        carimbo = datetime.now().strftime("%H:%M:%S")
        with self._trava:
            self.eventos.append((carimbo, texto))
        log.log(nivel, texto)

    # ------------------------------------------------- mensagens do ESP32
    def ao_receber(self, msg: Dict[str, Any]) -> None:
        tipo = protocolo.tipo_mensagem(msg)
        if tipo == "telemetria":
            self._ao_receber_telemetria(msg)
        elif tipo == "ack":
            self._ao_receber_ack(msg)
        else:
            log.debug("mensagem ignorada: %s", msg)

    def _ao_receber_telemetria(self, tel: Dict[str, Any]) -> None:
        agora = time.time()
        with self._trava:
            anterior = self.telemetria.get("estado")
            falha_anterior = self.telemetria.get("falha", "")
            self.telemetria = tel
            self.telemetria_em = time.monotonic()
            voltou = not self.esp32_online
            self.esp32_online = True
            self.historico.append(
                (agora, float(tel.get("temp_atual", 0.0)), float(tel.get("setpoint", 0.0)),
                 float(tel.get("potencia", 0.0)), str(tel.get("estado", "")))
            )
        if voltou:
            self.evento("ESP32 online (telemetria recebida)")
        estado = tel.get("estado")
        if anterior is not None and estado != anterior:
            extra = f" — falha: {tel.get('falha')}" if estado == "FALHA" else ""
            self.evento(f"estado {anterior} → {estado} (T={tel.get('temp_atual')} °C){extra}")
        elif estado == "FALHA" and tel.get("falha") != falha_anterior:
            self.evento(f"falha: {tel.get('falha')}", logging.WARNING)
        try:
            self.registrador.registrar(tel)
        except OSError as e:  # cartão cheio / somente leitura
            self.evento(f"erro ao gravar log no microSD: {e}", logging.ERROR)

    def _ao_receber_ack(self, msg: Dict[str, Any]) -> None:
        nome, ok, erro = protocolo.resultado_ack(msg)
        with self._trava:
            alvo = next((p for p in self._pendentes if p.nome == nome and not p.evento.is_set()), None)
            if alvo is not None:
                self._pendentes.remove(alvo)
        if alvo is not None:
            alvo.resposta = msg
            alvo.evento.set()
        elif nome == "EMERGENCIA":
            self.evento("PARADA DE EMERGÊNCIA acionada no botão local do forno", logging.WARNING)
        elif nome not in ("PING", "?"):
            log.debug("ACK sem solicitante: %s", msg)
        if not ok and nome != "PING":
            log.info("ESP32 recusou %s: %s", nome, erro)

    # ------------------------------------------------- comandos para o ESP32
    def enviar_comando(self, comando: str, timeout: float = TIMEOUT_ACK_S, **params: Any) -> Dict[str, Any]:
        """Valida, envia e espera o ACK. Retorna {'ok': bool, 'erro': str|None, ...}."""
        try:
            msg = protocolo.montar_comando(comando, **params)
        except protocolo.ErroProtocolo as e:
            return {"ok": False, "erro": "parametro_invalido", "detalhe": str(e)}
        nome = msg["comando"]
        pend = _Pendente(nome)
        with self._trava:
            self._pendentes.append(pend)
        if self.enlace is None or not self.enlace.enviar(msg):
            with self._trava:
                if pend in self._pendentes:
                    self._pendentes.remove(pend)
            return {"ok": False, "erro": "sem_conexao"}
        if not pend.evento.wait(timeout):
            with self._trava:
                if pend in self._pendentes:
                    self._pendentes.remove(pend)
            if nome != "PING":
                self.evento(f"comando {nome} sem resposta do ESP32", logging.WARNING)
            return {"ok": False, "erro": "timeout"}
        _, ok, erro = protocolo.resultado_ack(pend.resposta or {})
        if nome not in ("PING", "STATUS"):
            texto = f"comando {protocolo_resumo(msg)} → {'ok' if ok else erro}"
            self.evento(texto, logging.INFO if ok else logging.WARNING)
        return {"ok": ok, "erro": erro}

    # --------------------------------------------------- threads auxiliares
    def iniciar_threads(self) -> None:
        for alvo, nome in ((self._heartbeat, "heartbeat"), (self._supervisor, "supervisor")):
            t = threading.Thread(target=alvo, name=nome, daemon=True)
            t.start()
            self._threads.append(t)

    def parar(self) -> None:
        self._parar.set()
        self.registrador.fechar()

    def _heartbeat(self) -> None:
        while not self._parar.wait(PERIODO_HEARTBEAT_S):
            if self.enlace is not None and self.enlace.conectado:
                self.enviar_comando("PING", timeout=1.0)

    def _supervisor(self) -> None:
        while not self._parar.wait(0.5):
            with self._trava:
                idade = None if self.telemetria_em is None else time.monotonic() - self.telemetria_em
                caiu = self.esp32_online and idade is not None and idade > TIMEOUT_TELEMETRIA_S
                if caiu:
                    self.esp32_online = False
            if caiu:
                self.evento(f"ESP32 OFFLINE: sem telemetria há {idade:.1f} s", logging.WARNING)

    def ao_mudar_conexao(self, aberta: bool) -> None:
        self.porta_aberta = aberta
        self.evento("porta serial aberta" if aberta else "porta serial fechada",
                    logging.INFO if aberta else logging.WARNING)

    # ----------------------------------------------------------- consulta
    def instantaneo(self, desde: float = 0.0) -> Dict[str, Any]:
        with self._trava:
            idade = None if self.telemetria_em is None else round(time.monotonic() - self.telemetria_em, 1)
            hist = [h for h in self.historico if h[0] > desde]
            return {
                "telemetria": dict(self.telemetria),
                "esp32_online": self.esp32_online,
                "porta_aberta": self.porta_aberta,
                "idade_telemetria_s": idade,
                "sessao_log": self.registrador.arquivo_atual.name if self.registrador.arquivo_atual else None,
                "perdas_seq": self.registrador.perdas_seq,
                "eventos": list(self.eventos)[-15:],
                "historico": [
                    {"t": round(h[0], 3), "temp": h[1], "sp": h[2], "pot": h[3], "estado": h[4]} for h in hist
                ],
                "agora": time.time(),
            }


def protocolo_resumo(msg: Dict[str, Any]) -> str:
    partes = [msg["comando"]] + [f"{k}={v}" for k, v in msg.items() if k != "comando"]
    return " ".join(partes)
