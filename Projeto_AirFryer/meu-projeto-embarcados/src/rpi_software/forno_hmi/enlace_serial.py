"""Enlace serial com o ESP32 (thread dedicada de recepção + escrita protegida).

Usa pyserial `serial_for_url`, então aceita tanto uma porta real
(/dev/serial0, /dev/ttyAMA0, /dev/ttyUSB0) quanto URLs de teste
(loop://, socket://host:porta) ou o pseudo-terminal do simulador SIL.
Reconecta automaticamente se a porta sumir (ex.: cabo USB-TTL removido).
"""
from __future__ import annotations

import logging
import threading
import time
from typing import Any, Callable, Dict, Optional

import serial  # pyserial

from . import protocolo

log = logging.getLogger("forno.serial")


class EnlaceSerial(threading.Thread):
    def __init__(
        self,
        porta: str,
        baud: int,
        ao_receber: Callable[[Dict[str, Any]], None],
        ao_mudar_conexao: Optional[Callable[[bool], None]] = None,
    ) -> None:
        super().__init__(name="enlace-serial", daemon=True)
        self.porta = porta
        self.baud = baud
        self._ao_receber = ao_receber
        self._ao_mudar_conexao = ao_mudar_conexao
        self._ser: Optional[serial.SerialBase] = None
        self._trava_escrita = threading.Lock()
        self._parar = threading.Event()
        self.linhas_invalidas = 0
        self.linhas_recebidas = 0

    # ------------------------------------------------------------------ API
    @property
    def conectado(self) -> bool:
        return self._ser is not None and self._ser.is_open

    def enviar(self, msg: Dict[str, Any]) -> bool:
        dados = protocolo.codificar(msg)
        with self._trava_escrita:
            ser = self._ser
            if ser is None or not ser.is_open:
                return False
            try:
                ser.write(dados)
                ser.flush()
                return True
            except (serial.SerialException, OSError) as e:
                log.warning("falha ao escrever na serial: %s", e)
                self._fechar()
                return False

    def parar(self) -> None:
        self._parar.set()
        self._fechar()

    # ------------------------------------------------------------- interno
    def _abrir(self) -> bool:
        try:
            ser = serial.serial_for_url(self.porta, baudrate=self.baud, timeout=0.2)
            ser.reset_input_buffer()
        except (serial.SerialException, OSError, ValueError) as e:
            log.debug("porta %s indisponível: %s", self.porta, e)
            return False
        self._ser = ser
        log.info("porta %s aberta (%d bps, 8N1)", self.porta, self.baud)
        if self._ao_mudar_conexao:
            self._ao_mudar_conexao(True)
        return True

    def _fechar(self) -> None:
        ser, self._ser = self._ser, None
        if ser is not None:
            try:
                ser.close()
            except Exception:  # noqa: BLE001
                pass
            if self._ao_mudar_conexao:
                self._ao_mudar_conexao(False)

    def run(self) -> None:
        buffer = bytearray()
        while not self._parar.is_set():
            if not self.conectado and not self._abrir():
                self._parar.wait(1.0)
                continue
            try:
                ser = self._ser
                if ser is None:
                    continue
                dados = ser.read(ser.in_waiting or 1)  # bloqueia até 200 ms
            except (serial.SerialException, OSError, TypeError) as e:
                if not self._parar.is_set():
                    log.warning("erro de leitura na serial: %s (reconectando)", e)
                self._fechar()
                buffer.clear()
                self._parar.wait(1.0)
                continue
            if not dados:
                continue
            buffer.extend(dados)
            while True:
                i = buffer.find(b"\n")
                if i < 0:
                    if len(buffer) > 4 * protocolo.TAMANHO_MAX_LINHA:  # lixo sem '\n'
                        buffer.clear()
                        self.linhas_invalidas += 1
                    break
                linha = bytes(buffer[:i])
                del buffer[: i + 1]
                if not linha.strip():
                    continue
                try:
                    msg = protocolo.decodificar(linha)
                except protocolo.ErroProtocolo as e:
                    self.linhas_invalidas += 1
                    log.debug("linha descartada (%s): %r", e, linha[:80])
                    continue
                self.linhas_recebidas += 1
                try:
                    self._ao_receber(msg)
                except Exception:  # noqa: BLE001 — uma falha no consumidor não derruba o enlace
                    log.exception("erro ao processar mensagem")
        self._fechar()


def esperar(condicao: Callable[[], bool], timeout: float, passo: float = 0.02) -> bool:
    """Utilitário de testes: espera `condicao()` ficar verdadeira."""
    limite = time.monotonic() + timeout
    while time.monotonic() < limite:
        if condicao():
            return True
        time.sleep(passo)
    return condicao()
