"""Protocolo UART ESP32 <-> Raspberry Pi: JSON, uma mensagem por linha ('\\n').

Espelha lib/forno_core/src/protocolo.h do firmware. Mantido sem dependências
externas para poder ser testado isoladamente (tests/test_protocolo.py).
"""
from __future__ import annotations

import json
from typing import Any, Dict, Optional, Tuple

TAMANHO_MAX_LINHA = 255

COMANDOS = ("START", "STOP", "PAUSE", "RESUME", "SET", "RESET", "PING", "STATUS", "CONFIG")
ESTADOS = ("OCIOSO", "PREAQUECENDO", "COZINHANDO", "PAUSADO", "RESFRIANDO", "FALHA")
ESTADOS_ATIVOS = ("PREAQUECENDO", "COZINHANDO", "PAUSADO", "RESFRIANDO", "FALHA")

# Campos mínimos de telemetria (os quatro primeiros são os do roteiro).
CAMPOS_TELEMETRIA = ("temp_atual", "setpoint", "status_heater", "fan_speed", "estado")

# Faixas validadas também na RPi (defesa em profundidade; o ESP32 valida de novo).
TEMP_MIN, TEMP_MAX = 40.0, 230.0
TEMPO_MIN, TEMPO_MAX = 1, 60


class ErroProtocolo(ValueError):
    """Mensagem malformada ou parâmetro inválido."""


def codificar(msg: Dict[str, Any]) -> bytes:
    """Serializa um objeto em uma linha JSON compacta terminada em '\\n'."""
    linha = json.dumps(msg, separators=(",", ":"), ensure_ascii=True)
    if len(linha) > TAMANHO_MAX_LINHA:
        raise ErroProtocolo(f"mensagem com {len(linha)} bytes excede {TAMANHO_MAX_LINHA}")
    return (linha + "\n").encode("ascii")


def decodificar(linha: bytes | str) -> Dict[str, Any]:
    """Converte uma linha recebida em dict. Lança ErroProtocolo se inválida."""
    if isinstance(linha, bytes):
        linha = linha.decode("utf-8", errors="replace")
    linha = linha.strip()
    if not linha:
        raise ErroProtocolo("linha vazia")
    try:
        obj = json.loads(linha)
    except json.JSONDecodeError as e:
        raise ErroProtocolo(f"JSON inválido: {e.msg}") from None
    if not isinstance(obj, dict):
        raise ErroProtocolo("esperado um objeto JSON")
    return obj


def tipo_mensagem(msg: Dict[str, Any]) -> str:
    """'telemetria', 'ack' ou 'desconhecida'."""
    if "ack" in msg:
        return "ack"
    if all(c in msg for c in CAMPOS_TELEMETRIA):
        return "telemetria"
    return "desconhecida"


def _numero(v: Any, nome: str) -> float:
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        try:
            v = float(v)
        except (TypeError, ValueError):
            raise ErroProtocolo(f"'{nome}' deve ser numérico") from None
    return float(v)


def montar_comando(comando: str, **params: Any) -> Dict[str, Any]:
    """Valida e monta um comando RPi -> ESP32."""
    comando = str(comando).upper()
    if comando not in COMANDOS:
        raise ErroProtocolo(f"comando desconhecido: {comando}")
    msg: Dict[str, Any] = {"comando": comando}

    if comando in ("START", "SET"):
        if "temp_target" not in params or params["temp_target"] in (None, ""):
            raise ErroProtocolo("'temp_target' é obrigatório")
        t = _numero(params["temp_target"], "temp_target")
        if not TEMP_MIN <= t <= TEMP_MAX:
            raise ErroProtocolo(f"temp_target fora da faixa {TEMP_MIN:g}–{TEMP_MAX:g} °C")
        msg["temp_target"] = round(t, 1)
        tempo = params.get("tempo_min")
        if comando == "START" and tempo in (None, ""):
            raise ErroProtocolo("'tempo_min' é obrigatório")
        if tempo not in (None, ""):
            m = _numero(tempo, "tempo_min")
            if not float(m).is_integer() or not TEMPO_MIN <= m <= TEMPO_MAX:
                raise ErroProtocolo(f"tempo_min deve ser inteiro entre {TEMPO_MIN} e {TEMPO_MAX}")
            msg["tempo_min"] = int(m)

    elif comando == "CONFIG":
        if "modo" in params and params["modo"] not in (None, ""):
            modo = str(params["modo"]).upper()
            if modo not in ("PID", "LIGA_DESLIGA"):
                raise ErroProtocolo("modo deve ser PID ou LIGA_DESLIGA")
            msg["modo"] = modo
        for k in ("kp", "ki", "kd", "histerese"):
            if k in params and params[k] not in (None, ""):
                v = _numero(params[k], k)
                if v < 0:
                    raise ErroProtocolo(f"'{k}' não pode ser negativo")
                msg[k] = v
        if "ventoinha" in params and params["ventoinha"] not in (None, ""):
            v = _numero(params["ventoinha"], "ventoinha")
            if not 0 <= v <= 100:
                raise ErroProtocolo("ventoinha deve estar entre 0 e 100 %")
            msg["ventoinha"] = int(round(v))
        if len(msg) == 1:
            raise ErroProtocolo("CONFIG sem parâmetros")
    return msg


def resultado_ack(msg: Dict[str, Any]) -> Tuple[str, bool, Optional[str]]:
    """(nome_do_comando, ok, erro)"""
    return str(msg.get("ack", "?")), bool(msg.get("ok", False)), msg.get("erro")


DESCRICAO_ERROS = {
    "temp_fora_da_faixa": "Temperatura fora da faixa aceita pelo controlador",
    "tempo_fora_da_faixa": "Tempo fora da faixa aceita",
    "estado_invalido": "Comando não permitido no estado atual",
    "em_falha": "Forno em FALHA: corrija a causa e envie RESET",
    "cesto_aberto": "Cesto aberto: feche o cesto",
    "parametro_invalido": "Parâmetro inválido",
    "comando_desconhecido": "Comando desconhecido",
    "json_invalido": "Mensagem malformada",
    "fila_cheia": "Controlador ocupado, tente novamente",
    "timeout": "Sem resposta do ESP32",
    "sem_conexao": "Porta serial indisponível",
}
