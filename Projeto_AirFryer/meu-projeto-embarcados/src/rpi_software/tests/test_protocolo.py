import pytest

from forno_hmi import protocolo as p


def test_codifica_exemplo_do_roteiro():
    msg = p.montar_comando("START", tempo_min=15, temp_target=200)
    assert msg == {"comando": "START", "temp_target": 200.0, "tempo_min": 15}
    linha = p.codificar(msg)
    assert linha.endswith(b"\n") and linha.count(b"\n") == 1
    assert p.decodificar(linha) == msg


def test_decodifica_telemetria_do_roteiro():
    tel = p.decodificar('{"temp_atual": 185.5, "setpoint": 200.0, "status_heater": 1, "fan_speed": 80, '
                        '"estado": "COZINHANDO"}\r\n')
    assert p.tipo_mensagem(tel) == "telemetria"
    assert tel["temp_atual"] == 185.5


def test_ack():
    m = p.decodificar(b'{"ack":"START","ok":false,"erro":"cesto_aberto"}')
    assert p.tipo_mensagem(m) == "ack"
    assert p.resultado_ack(m) == ("START", False, "cesto_aberto")


@pytest.mark.parametrize("linha", ["", "   ", "{", "[1,2]", "nao json", b"\xff\xfe"])
def test_linhas_invalidas(linha):
    with pytest.raises(p.ErroProtocolo):
        p.decodificar(linha)


@pytest.mark.parametrize(
    "cmd,params",
    [
        ("START", {"tempo_min": 15}),                   # falta temperatura
        ("START", {"temp_target": 200}),                # falta tempo
        ("START", {"temp_target": 300, "tempo_min": 5}),  # fora da faixa
        ("START", {"temp_target": 200, "tempo_min": 2.5}),  # tempo não inteiro
        ("START", {"temp_target": "abc", "tempo_min": 5}),
        ("SET", {}),
        ("CONFIG", {}),
        ("CONFIG", {"ventoinha": 150}),
        ("CONFIG", {"modo": "FUZZY"}),
        ("CONFIG", {"kp": -1}),
        ("DESLIGA_TUDO", {}),
    ],
)
def test_validacao_de_comandos(cmd, params):
    with pytest.raises(p.ErroProtocolo):
        p.montar_comando(cmd, **params)


def test_config_e_set():
    assert p.montar_comando("config", modo="liga_desliga", histerese=3) == {
        "comando": "CONFIG", "modo": "LIGA_DESLIGA", "histerese": 3.0}
    assert p.montar_comando("SET", temp_target="190") == {"comando": "SET", "temp_target": 190.0}


def test_tamanho_maximo():
    with pytest.raises(p.ErroProtocolo):
        p.codificar({"comando": "X" * 300})
