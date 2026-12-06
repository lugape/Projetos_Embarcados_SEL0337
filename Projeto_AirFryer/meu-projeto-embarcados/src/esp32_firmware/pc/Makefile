# -----------------------------------------------------------------------------
#  Compilação NATIVA (PC Linux/macOS) do núcleo do firmware:
#    make test   -> testes unitários do controlador/PID/protocolo
#    make sil    -> simulador SIL (porta serial virtual + modelo térmico)
#  Requer g++ (C++11) e git (para baixar o ArduinoJson, header-only).
# -----------------------------------------------------------------------------
CXX      ?= g++
CXXFLAGS ?= -std=c++11 -O2 -Wall -Wextra -Wno-unused-parameter
CORE     := ../lib/forno_core/src
AJSON    := third_party/ArduinoJson/src
INC      := -I$(CORE) -I$(AJSON)
SRC_CORE := $(CORE)/pid.cpp $(CORE)/controlador.cpp $(CORE)/protocolo.cpp $(CORE)/modelo_termico.cpp

.PHONY: all test sil deps clean
all: test sil

deps: $(AJSON)/ArduinoJson.h
$(AJSON)/ArduinoJson.h:
	git clone --depth 1 -b v7.4.2 https://github.com/bblanchon/ArduinoJson.git third_party/ArduinoJson

testes: testes.cpp $(SRC_CORE) | deps
	$(CXX) $(CXXFLAGS) $(INC) -o $@ testes.cpp $(SRC_CORE) -lm

sil_forno: sil_main.cpp $(SRC_CORE) | deps
	$(CXX) $(CXXFLAGS) $(INC) -o $@ sil_main.cpp $(SRC_CORE) -lm

test: testes
	./testes

sil: sil_forno

clean:
	rm -f testes sil_forno
