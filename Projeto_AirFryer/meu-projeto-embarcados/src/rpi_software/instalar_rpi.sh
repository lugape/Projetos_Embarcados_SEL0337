#!/usr/bin/env bash
# =============================================================================
#  Instalação na Raspberry Pi (Raspberry Pi OS Bookworm). Executar com sudo:
#     sudo ./instalar_rpi.sh
#  1) habilita a UART de hardware em GPIO14/15 (sem console serial) e o I2C
#  2) copia o software para /opt/forno-hmi e cria um venv com as dependências
#  3) instala e inicia o serviço systemd forno-hmi
#  Reinicie a placa ao final (necessário para a UART/overlay).
# =============================================================================
set -euo pipefail
[[ $EUID -eq 0 ]] || { echo "execute com sudo"; exit 1; }
AQUI="$(cd "$(dirname "$0")" && pwd)"
CFG=/boot/firmware/config.txt; [[ -f $CFG ]] || CFG=/boot/config.txt

echo ">> UART: hardware habilitado, console serial desabilitado"
raspi-config nonint do_serial_hw 0 || echo "!! ajuste manual: raspi-config > Interface Options > Serial Port (hardware SIM)"
raspi-config nonint do_serial_cons 1 || echo "!! ajuste manual: raspi-config > Interface Options > Serial Port (login shell NAO)"
echo ">> I2C habilitado (LCD opcional)"
raspi-config nonint do_i2c 0
# RPi 3B+/Zero 2W: o UART PL011 fica com o Bluetooth; o overlay o devolve para GPIO14/15.
grep -q "^dtoverlay=disable-bt" "$CFG" || echo "dtoverlay=disable-bt" >> "$CFG"
systemctl disable --now hciuart 2>/dev/null || true

echo ">> dependências do sistema"
apt-get update -q
apt-get install -y -q python3-venv python3-pip i2c-tools

echo ">> copiando para /opt/forno-hmi"
mkdir -p /opt/forno-hmi
cp -r "$AQUI/forno_hmi" "$AQUI/tools" "$AQUI/requirements.txt" /opt/forno-hmi/
python3 -m venv /opt/forno-hmi/venv
/opt/forno-hmi/venv/bin/pip install -q -r /opt/forno-hmi/requirements.txt

echo ">> serviço systemd"
install -d -o pi -g pi /home/pi/forno_logs
usermod -aG dialout,i2c pi
cp "$AQUI/forno-hmi.service" /etc/systemd/system/
systemctl daemon-reload
systemctl enable forno-hmi

echo "Pronto. Reinicie (sudo reboot). Depois: http://$(hostname -I | awk '{print $1}'):8080"
echo "Logs: journalctl -u forno-hmi -f   |   CSV em /home/pi/forno_logs"
