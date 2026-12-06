#!/usr/bin/env bash
# =============================================================================
#  Ensaio ponta a ponta em Software-in-the-Loop (sem hardware):
#    simulador do ESP32 (mesmo núcleo C++ do firmware + modelo térmico)
#      <-- pseudo-terminal serial, JSON 115200 -->
#    software da Raspberry Pi (forno_hmi: HMI web + log CSV)
#
#  Roteiro do ensaio (igual ao exemplo do roteiro da disciplina):
#    START 200 °C / 15 min -> preaquecimento -> cozimento -> cesto aberto 20 s
#    no meio do preparo ("chacoalhar as batatas") -> fim -> resfriamento.
#
#  Uso:  tools/roda_sil.sh [VELOCIDADE] [DIR_SAIDA]
#        VELOCIDADE=1 -> tempo real (~22 min); 20 -> ~1 min (timestamps comprimidos)
# =============================================================================
set -euo pipefail
VEL="${1:-1}"
SAIDA="${2:-/tmp/forno_sil}"
AQUI="$(cd "$(dirname "$0")/.." && pwd)"          # src/rpi_software
FW="$AQUI/../esp32_firmware/pc"
PORTA=/tmp/ttyFORNO_SIL
HTTP=18080

make -s -C "$FW" sil
rm -rf "$SAIDA" && mkdir -p "$SAIDA"

"$FW/sil_forno" --link "$PORTA" --velocidade "$VEL" --cesto 750:20 2> "$SAIDA/sil.log" &
PID_SIL=$!
trap 'kill $PID_HMI $PID_SIL 2>/dev/null || true' EXIT
sleep 0.5

cd "$AQUI"
python3 -m forno_hmi --porta "$PORTA" --http-porta "$HTTP" --dir-logs "$SAIDA" > "$SAIDA/hmi.log" 2>&1 &
PID_HMI=$!

CLI="python3 $AQUI/tools/forno_cli.py --url http://127.0.0.1:$HTTP"
for _ in $(seq 50); do $CLI estado >/dev/null 2>&1 && break; sleep 0.2; done
sleep 2
$CLI start --temp 200 --tempo 15
TIMEOUT=$(python3 -c "print(int(1500/$VEL)+60)")
$CLI espera --estado RESFRIANDO --timeout "$TIMEOUT"
$CLI espera --estado OCIOSO --timeout "$TIMEOUT"
sleep 2

CSV=$(ls -1 "$SAIDA"/log_*.csv | head -1)
echo "log gerado: $CSV ($(wc -l < "$CSV") linhas)"
python3 "$AQUI/tools/grafico_log.py" "$CSV" -o "$SAIDA/grafico.png" \
  --titulo "Ensaio SIL — START 200 °C / 15 min, cesto aberto 20 s durante o preparo"
