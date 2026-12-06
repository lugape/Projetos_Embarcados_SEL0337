"""Ponto de entrada:  python3 -m forno_hmi --porta /dev/serial0

Sobe, em uma única aplicação (processo) com várias threads:
  enlace serial (RX) · heartbeat · supervisor · LCD opcional · servidor web
"""
from __future__ import annotations

import argparse
import logging
import logging.handlers
import signal
import sys
import threading
from pathlib import Path

from werkzeug.serving import make_server

from .enlace_serial import EnlaceSerial
from .lcd import iniciar_lcd
from .nucleo import Nucleo
from .registrador import RegistradorCSV
from .web import criar_app


def argumentos(argv=None) -> argparse.Namespace:
    p = argparse.ArgumentParser(prog="forno_hmi", description="HMI/registro do Forno Inteligente (Raspberry Pi)")
    p.add_argument("--porta", default="/dev/serial0",
                   help="UART ligada ao ESP32 (padrão /dev/serial0). Aceita URLs pyserial, ex. socket://host:porta")
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--dir-logs", default="~/forno_logs", help="diretório dos CSV (no microSD)")
    p.add_argument("--host", default="0.0.0.0")
    p.add_argument("--http-porta", type=int, default=8080)
    p.add_argument("--lcd", action="store_true", help="ativa LCD 16x2 I2C (PCF8574)")
    p.add_argument("--lcd-endereco", type=lambda s: int(s, 0), default=0x27)
    p.add_argument("--temp-max-ui", type=float, default=230.0,
                   help="limite exibido na HMI (use 110 com DS18B20)")
    p.add_argument("--verbose", "-v", action="store_true")
    return p.parse_args(argv)


def configurar_logs(dir_logs: Path, verbose: bool) -> None:
    fmt = logging.Formatter("%(asctime)s %(levelname)-7s %(name)s: %(message)s")
    raiz = logging.getLogger()
    raiz.setLevel(logging.DEBUG if verbose else logging.INFO)
    console = logging.StreamHandler(sys.stdout)
    console.setFormatter(fmt)
    raiz.addHandler(console)
    arq = logging.handlers.RotatingFileHandler(dir_logs / "eventos.log", maxBytes=1_000_000, backupCount=3,
                                               encoding="utf-8")
    arq.setFormatter(fmt)
    raiz.addHandler(arq)
    logging.getLogger("werkzeug").setLevel(logging.WARNING)


def main(argv=None) -> int:
    args = argumentos(argv)
    dir_logs = Path(args.dir_logs).expanduser()
    dir_logs.mkdir(parents=True, exist_ok=True)
    configurar_logs(dir_logs, args.verbose)
    log = logging.getLogger("forno")

    registrador = RegistradorCSV(dir_logs)
    nucleo = Nucleo(registrador)
    enlace = EnlaceSerial(args.porta, args.baud, nucleo.ao_receber, nucleo.ao_mudar_conexao)
    nucleo.enlace = enlace
    enlace.start()
    nucleo.iniciar_threads()
    lcd = iniciar_lcd(nucleo, args.lcd_endereco) if args.lcd else None

    app = criar_app(nucleo, temp_max_ui=args.temp_max_ui)
    servidor = make_server(args.host, args.http_porta, app, threaded=True)
    log.info("HMI web em http://%s:%d  |  serial %s @ %d  |  logs em %s",
             args.host, args.http_porta, args.porta, args.baud, dir_logs)

    def encerrar(signum, _frame):
        log.info("sinal %s recebido: encerrando", signum)
        # shutdown() precisa rodar em outra thread (serve_forever está nesta).
        threading.Thread(target=servidor.shutdown, daemon=True).start()

    signal.signal(signal.SIGTERM, encerrar)
    signal.signal(signal.SIGINT, encerrar)
    try:
        servidor.serve_forever()
    finally:
        if lcd:
            lcd.parar()
        nucleo.parar()
        enlace.parar()
        log.info("encerrado")
    return 0


if __name__ == "__main__":
    sys.exit(main())
