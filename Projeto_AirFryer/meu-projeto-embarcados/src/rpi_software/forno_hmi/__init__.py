"""forno_hmi — camada de alto nível (Linux embarcado / Raspberry Pi) do
Forno Elétrico Inteligente (SEL0337 — Projeto Final, Tema 3).

Responsabilidades (ver README, seção 3.3):
  * interface com o usuário (HMI web + LCD I2C opcional);
  * supervisão do enlace UART com o ESP32 (heartbeat, timeout, ACKs);
  * registro persistente da telemetria em CSV no cartão microSD;
  * orquestração como serviço systemd.
"""

__version__ = "1.0.0"
