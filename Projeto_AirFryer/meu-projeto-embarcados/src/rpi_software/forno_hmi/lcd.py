"""HMI local opcional: display LCD 16x2 com módulo I2C (PCF8574, endereço 0x27).

Linha 1:  "185.5/200C P 63%"
Linha 2:  "COZ 08:32 V 80% "

Atenção (hardware): muitos módulos PCF8574 vêm com resistores de pull-up para
5 V nas linhas SDA/SCL. Os GPIOs da Raspberry Pi NÃO toleram 5 V: alimente o
módulo em 3,3 V (se o LCD aceitar) ou use um conversor de nível bidirecional.
Se a biblioteca RPLCD ou o barramento I2C não estiverem disponíveis, o LCD é
simplesmente desativado (o sistema continua com a HMI web).
"""
from __future__ import annotations

import logging
import threading

log = logging.getLogger("forno.lcd")

ABREV = {
    "OCIOSO": "PRONTO", "PREAQUECENDO": "PREAQ", "COZINHANDO": "COZ",
    "PAUSADO": "PAUSA", "RESFRIANDO": "RESFR", "FALHA": "FALHA",
}


def formatar(tel: dict, online: bool) -> tuple[str, str]:
    if not online or not tel:
        return "Forno SEL0337   ", "ESP32 offline   "
    t = tel.get("temp_atual", 0.0)
    sp = tel.get("setpoint", 0.0)
    l1 = f"{t:5.1f}/{sp:3.0f}C P{tel.get('potencia', 0):3.0f}%"
    est = tel.get("estado", "")
    if est == "FALHA":
        l2 = f"FALHA {tel.get('falha', '')}"
    else:
        r = int(tel.get("tempo_restante_s", 0))
        l2 = f"{ABREV.get(est, est)[:5]:<5} {r // 60:02d}:{r % 60:02d} V{tel.get('fan_speed', 0):3d}%"
    return l1[:16].ljust(16), l2[:16].ljust(16)


class DisplayLCD(threading.Thread):
    def __init__(self, nucleo, endereco: int = 0x27, barramento: int = 1) -> None:
        super().__init__(name="lcd", daemon=True)
        self.nucleo = nucleo
        self._parar = threading.Event()
        from RPLCD.i2c import CharLCD  # importação tardia: dependência opcional

        self.lcd = CharLCD("PCF8574", endereco, port=barramento, cols=16, rows=2, charmap="A00")
        self.lcd.clear()

    def run(self) -> None:
        anterior = ("", "")
        while not self._parar.wait(1.0):
            snap = self.nucleo.instantaneo(desde=float("inf"))
            linhas = formatar(snap["telemetria"], snap["esp32_online"])
            if linhas != anterior:
                try:
                    self.lcd.cursor_pos = (0, 0)
                    self.lcd.write_string(linhas[0])
                    self.lcd.cursor_pos = (1, 0)
                    self.lcd.write_string(linhas[1])
                    anterior = linhas
                except OSError as e:
                    log.warning("erro no LCD I2C: %s", e)

    def parar(self) -> None:
        self._parar.set()


def iniciar_lcd(nucleo, endereco: int = 0x27):
    try:
        d = DisplayLCD(nucleo, endereco)
    except Exception as e:  # noqa: BLE001 — ImportError, OSError (sem I2C) etc.
        log.warning("LCD desativado: %s", e)
        return None
    d.start()
    log.info("LCD I2C ativo no endereço 0x%02X", endereco)
    return d
