# Firmware do ESP32 (camada de tempo real)

Framework Arduino-ESP32 (FreeRTOS + ESP-IDF) com PlatformIO. Detalhes de projeto no
[README principal, seção 3.5](../../README.md#35-firmware-do-esp32-freertos).

```
include/config.h          pinagem, períodos das tarefas, faixas por sensor
src/main.cpp              tarefas FreeRTOS, drivers (DS18B20, MAX6675, SSR, PWM), ISR, IPC
lib/forno_core/src/
  controlador.{h,cpp}     máquina de estados, temporizador, política da ventoinha, proteções
  pid.{h,cpp}             PID discreto (derivada na medição, filtro, anti-windup)
  protocolo.{h,cpp}       JSON por linha (ArduinoJson 7): comandos, ACK, telemetria
  modelo_termico.{h,cpp}  planta simplificada (sensor virtual e simulador SIL)
pc/
  testes.cpp              107 verificações unitárias do núcleo (g++ no PC)
  sil_main.cpp            simulador SIL: porta serial virtual + modelo térmico
  Makefile                make test | make sil
```

## Variantes de compilação

| Ambiente | Sensor | Faixa de setpoint | Uso |
|---|---|---|---|
| `esp32dev` (padrão) | DS18B20 (1-Wire, GPIO4) | 40–110 °C | bancada |
| `esp32dev_termopar` | termopar K + MAX6675 (SPI) | 40–230 °C | faixa real de air fryer |
| `esp32dev_simulado` | virtual (modelo térmico no ESP32) | 40–230 °C | demonstração só com LEDs; ignora a chave do cesto |

```bash
pio run -e esp32dev -t upload && pio device monitor
```

**Arduino IDE:** crie uma pasta de sketch `forno/` com um `forno.ino` **vazio** e copie para ela
`src/main.cpp`, `include/config.h` e o conteúdo de `lib/forno_core/src/` (o `main.cpp` já define
`setup()`/`loop()`). Instale as bibliotecas ArduinoJson 7, OneWire e DallasTemperature.

> A chave do cesto (GPIO32) precisa estar **fechada para GND** para o `START` ser aceito. Em bancada,
> use um *jumper* GPIO32–GND (retirá-lo simula "abrir o cesto") ou compile com `-DUSAR_CHAVE_CESTO=0`.

## Testes no PC (sem placa)

```bash
make -C pc test     # baixa o ArduinoJson (header-only) na 1ª vez e roda os testes
make -C pc sil      # compila o simulador usado em ../rpi_software/tools/roda_sil.sh
```
