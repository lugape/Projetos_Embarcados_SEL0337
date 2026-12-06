# Software da Raspberry Pi (camada de alto nível)

Python 3 (pyserial + Flask). Detalhes no
[README principal, seção 3.6](../../README.md#36-software-da-raspberry-pi).

```
forno_hmi/
  __main__.py       ponto de entrada: python3 -m forno_hmi --porta /dev/serial0
  enlace_serial.py  thread de RX, escrita protegida, reconexão automática
  protocolo.py      validação/codificação dos comandos e decodificação da telemetria
  nucleo.py         estado do sistema, correlação comando↔ACK, heartbeat, supervisor
  registrador.py    CSV por ciclo no microSD (flush/fsync)
  web.py            HMI web + API REST (token opcional FORNO_TOKEN)
  lcd.py            LCD 16x2 I2C opcional (RPLCD)
  templates/, static/   página da HMI (sem CDN: funciona offline)
tests/              pytest: unidade + integração com o simulador SIL
tools/
  forno_cli.py      cliente de linha de comando da API
  grafico_log.py    gráfico + métricas de um CSV
  roda_sil.sh       ensaio ponta a ponta sem hardware
forno-hmi.service   unidade systemd
instalar_rpi.sh     habilita UART/I2C, cria venv, instala o serviço
```

## Uso rápido

```bash
pip install -r requirements.txt
python3 -m forno_hmi --porta /dev/serial0 --dir-logs ~/forno_logs   # na RPi
# HMI: http://<ip-da-rpi>:8080

python3 tools/forno_cli.py start --temp 200 --tempo 15
python3 tools/forno_cli.py estado
```

Sem hardware: `tools/roda_sil.sh 20` executa o simulador do ESP32 (mesmo núcleo C++ do firmware)
ligado a esta aplicação por uma porta serial virtual, em velocidade 20x.
