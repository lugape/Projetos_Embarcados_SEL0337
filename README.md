# Forno Elétrico Inteligente (Air Fryer): ESP32 + Raspberry Pi

**SEL0337 – Projetos em Sistemas Embarcados · Projeto Final (Partes 1, 2 e 3)**
Escola de Engenharia de São Carlos – Universidade de São Paulo

| Integrante | Nº USP |
|---|---|
| Lucas Garcia Pereira | 15496307 |
| Eduardo Magaldi Magno | 15448780 |
| Vinícius Rafael Trindade | 15491900 |
| Thales Vasconcelos Aguiar de Oliveira | 15489730 |

---

## Sumário

- [Parte 1 – Caracterização de sistema embarcado](#parte-1--caracterização-de-sistema-embarcado)
  - [1.1 Produto escolhido](#11-produto-escolhido)
  - [1.2 Características técnicas](#12-características-técnicas)
  - [1.3 Validação científica (IEEE Xplore)](#13-validação-científica-ieee-xplore)
- [Parte 2 – Abordagem de co-design](#parte-2--abordagem-de-co-design-opcional)
- [Parte 3 – Projeto e implementação](#parte-3--projeto-e-implementação-tema-3-forno-inteligente)
  - [3.1 Problema e requisitos](#31-problema-e-requisitos)
  - [3.2 Arquitetura proposta e justificativa](#32-arquitetura-proposta-e-justificativa)
  - [3.3 Divisão de funções: microcontrolador × Linux embarcado](#33-divisão-de-funções-microcontrolador--linux-embarcado)
  - [3.4 Hardware](#34-hardware)
  - [3.5 Firmware do ESP32](#35-firmware-do-esp32-freertos)
  - [3.6 Software da Raspberry Pi](#36-software-da-raspberry-pi)
  - [3.7 Protocolo de comunicação](#37-protocolo-de-comunicação-uart--json)
  - [3.8 Resultados](#38-resultados)
  - [3.9 Como reproduzir](#39-como-reproduzir)
  - [3.10 Limitações e próximos passos](#310-limitações-e-próximos-passos)
- [Referências](#referências)

---

# Parte 1 – Caracterização de sistema embarcado

## 1.1 Produto escolhido

**Produto:** BlitzWolf **BW-AF1** *Smart Air Fryer* (fritadeira elétrica sem óleo com Wi-Fi). É um modelo de geração anterior, substituído pela BlitzHome BH-AF2.

**Por que este produto:** a BW-AF1 tem dois *teardowns* públicos independentes, com fotos internas, o módulo de rádio identificado e o mapa de *datapoints* do protocolo serial [1], [2], [3]. O módulo Wi-Fi (Tuya TYWE3S) e o protocolo de integração (TuyaMCU) têm documentação do fabricante [4], [6], [7]. O sucessor da mesma marca, a BlitzHome BH-AF2, também foi desmontado e confirma a arquitetura da família [5].

**Funções principais:** cozimento por convecção de ar quente com temperatura e tempo programáveis. Tem receitas pré-programadas: padrão, personalizada, batata, batata congelada, *nuggets*, frango, bife e peixe [2]. Permite alternar °C/°F, pausar e retomar (a retirada do cesto também pausa) e controlar e monitorar pelo aplicativo BlitzWolf ou Tuya Smart [1], [3].

**Aplicações típicas:** preparo doméstico de alimentos (fritura sem imersão em óleo, assados, reaquecimento).

**Segmento de mercado:** pequenos eletrodomésticos de cozinha, faixa de entrada/intermediária da casa conectada (*smart home*). O preço na época do *review* era de US$ 89,99, e o cesto tem volume máximo de 6 L [1].

**Ilustração técnica (elaborada pelo grupo a partir dos *teardowns*):**

![Arquitetura interna da BW-AF1](Projeto_AirFryer/meu-projeto-embarcados/docs/img/produto_bw_af1_arquitetura.png)

> **Fotos do produto real e dos componentes internos:** as fotos de desmontagem estão nas fontes [1] (*review*), [2] (abertura e gravação do módulo) e [3] (placas, relés e módulo). Por direitos autorais, as fotos não foram copiadas para este repositório. *Se o grupo tiver acesso a uma air fryer digital, recomenda-se inserir fotos próprias em `docs/img/`.*

**Arquitetura em uma frase:** a BW-AF1 usa **dois processadores**. Um **MCU principal** (sem marcação) controla o aparelho: relés, display, toque, buzzer e sensores. Um **módulo Wi-Fi Tuya TYWE3S (SoC ESP8266)** cuida da conectividade e da nuvem. Os dois conversam por **UART** usando o protocolo TuyaMCU [3], [4]. É a mesma separação "tempo real × conectividade/alto nível" adotada na Parte 3 (ESP32 × Raspberry Pi).

## 1.2 Características técnicas


| Item | BlitzWolf BW-AF1 | Fonte |
|---|---|---|
| **Unidade de processamento** | **(1) MCU principal**: chip **sem marcação** que roda o lado "MCU" do protocolo TuyaMCU. Fabricante, arquitetura e *clock* **não identificados**. **(2) SoC Wi-Fi ESP8266** (Espressif) dentro do módulo Tuya TYWE3S: CPU **Tensilica L106 32 bits (RISC, família Xtensa)**, até **160 MHz** | [3], [4], [8] |
| **Plataforma** | **Placas dedicadas** (PCB próprias): uma *placa base* de potência e uma *placa de controle* na tampa, ligadas por cabo. O rádio é um **módulo pré-certificado soldado** (abordagem "placa dedicada + módulo") | [1], [3] |
| **Memória** | Módulo TYWE3S: CPU 32 bits, **flash SPI de 1 MB** (manual antigo) ou **2 MB** (revisões posteriores) e **~50 KB de SRAM** disponíveis. Não há EEPROM física: o ESP8266 guarda configurações (credenciais Wi-Fi) na flash (inferido). Memória do MCU principal: não identificada | [4], [6] |
| **Sistema operacional** | Módulo: firmware **proprietário da Tuya** sobre o SDK da Espressif. O ESP8266 suporta RTOS e pilha Wi-Fi, mas o tipo exato usado pela Tuya não é público. MCU principal: **bare metal** (inferido) (laço de controle simples, típico de MCUs de eletrodomésticos) | [8], [9] |
| **Interfaces com fio** | **UART** MCU ↔ módulo com o protocolo TuyaMCU (o protocolo usa 9600 ou 115200 bps, 8N1 [7]). **I2C** entre o MCU e o controlador do display/toque (informado pelo autor do *teardown* nos comentários). **UART de gravação** no módulo (3V3, GND, TX, RX, GPIO0) | [2], [3], [7] |
| **Interfaces sem fio** | **Wi-Fi 2,4 GHz IEEE 802.11 b/g/n** (ESP8266). Não tem Bluetooth, Zigbee ou LoRa (o ESP8266 não tem Bluetooth) | [4], [8] |
| **Entradas e saídas (I/O)** | **GPIOs** do MCU para os relés FAN e HEAT e para o buzzer. **ADC** do MCU para o termistor (inferido). A varredura do toque fica no controlador do display. No sucessor BH-AF2, um **TM1668** faz o *scan* de teclas e o acionamento de LEDs/7 segmentos | [3], [5] |
| **Sensores** | **Temperatura da câmara**: valor reportado no dp 104. O tipo não aparece nas fontes. A categoria usa **termistor NTC** (ex.: a Xiaomi declara "NTC" em suas fritadeiras) (inferido). **Presença do cesto**: retirar o cesto pausa o preparo, por microchave (inferido). **Botões de toque** no painel, lidos por controlador I2C (tecnologia capacitiva (inferido)) | [3], [10] |
| **Atuadores** | **Resistência de aquecimento** acionada por **relé "HEAT"**. **Motor da ventoinha 230 V CA** acionado por **relé "FAN"**. **Buzzer** | [3] |
| **Alimentação** | Rede 220–240 V. Proteções de entrada: **varistor, capacitor, resistor-fusível e filtros**. A fonte de baixa tensão da BW-AF1 não foi descrita. No BH-AF2: fonte chaveada com controlador **KP3212DP**, lógica em 5 V e **LDO LM1117** de 3,3 V para o módulo Wi-Fi. Termofusível de segurança (inferido) (prática usual para atender aos ensaios de funcionamento anormal da IEC 60335 [11]) | [3], [5], [11] |
| **Reset / PMIC** | ESP8266: pino EN/RST com rede RC no módulo (inferido). Sem PMIC dedicado (aparelho ligado à rede, sem bateria) | [4] |
| **Firmware e atualizações** | O firmware do módulo evolui: versões novas fecharam a falha usada pelo Tuya-Convert (gravação OTA de terceiros), então a troca para Tasmota/OpenBeken exige gravação **serial**. Se as atualizações chegam ao usuário por OTA não está documentado. *Bootloader* do ESP8266 em ROM (modo de gravação com GPIO0 em nível baixo). Atualização do MCU principal: não documentada | [1], [2] |
| **Segurança e proteção** | Pareamento e controle pela nuvem Tuya (conta + chave local do dispositivo) (inferido). O ESP8266 não oferece *secure boot* nem criptografia de flash (recursos que só aparecem no ESP32) (inferido). Na prática, com acesso físico o firmware foi substituído pelos autores dos *teardowns*. Um caso real da mesma categoria é a Cosori CS158-AF, com **CVE-2020-28593**: chave AES estática no firmware, "modo desenvolvedor" sem autenticação e atualização a partir de URL arbitrária [12] | [2], [3], [12] |
| **Armazenamento externo** | — (sem cartão SD; receitas e configurações ficam na flash ou na nuvem) | [1] |
| **Interface com o usuário** | **Display LCD** com modo, contagem regressiva e ventoinha animada. **Botões de toque** laterais (temperatura e tempo) e inferiores (modo, iniciar/parar, liga/desliga). Ícones de receitas. **Buzzer**. **Aplicativo** com *datapoints* 101 liga/desliga, 103 temperatura-alvo, 104 temperatura atual, 105 tempo, 106 tempo restante, 108 unidade, 109 receita, 111 iniciar/pausar | [1], [2], [3] |

**Sensores e atuadores:** a air fryer **BlitzWolf BW-AF1** tem sensor de **temperatura da câmara**. O tipo não foi identificado nas fontes; pela prática da categoria, é provavelmente um **termistor NTC** lido pelo **ADC** do MCU. Tem também **detecção do cesto** (retirar o cesto pausa o preparo; provavelmente uma microchave lida por **GPIO**) e **botões de toque capacitivos** varridos por um controlador próprio que conversa com o MCU por **I2C**. Os atuadores são a **resistência de aquecimento** (relé "HEAT"), o **motor CA de 230 V da ventoinha** (relé "FAN") e o **buzzer**, todos acionados por **GPIOs** do MCU principal. O **display LCD** é acionado pelo mesmo controlador I2C. A conectividade fica no **módulo TYWE3S (ESP8266)**, ligado ao MCU por **UART** (protocolo TuyaMCU: quadro `55 AA | versão | comando | tamanho | dados | checksum` [7]).

## 1.3 Validação científica (IEEE Xplore)

> A busca deve ser refeita pelo grupo na **IEEE Xplore via VPN da USP**, com os termos e filtros abaixo, para confirmar o acesso ao texto completo. Os dois artigos têm DOI verificado.

### Artigo 1: tecnologia central (SoC Wi-Fi da família ESP)

- **Base:** IEEE Xplore
- **Termos de busca:** `("All Metadata":ESP32) AND ("All Metadata":ESP8266) AND ("All Metadata":"Internet of Things")`
- **Refinamento:** *Conferences*; ano de publicação = 2017
- **Referência (IEEE):** A. Maier, A. Sharp e Y. Vagapov, "Comparative analysis and practical implementation of the ESP32 microcontroller module for the internet of things," em *2017 Internet Technologies and Applications (ITA)*, Wrexham, UK, 2017, pp. 143–148, doi: [10.1109/ITECHA.2017.8101926](https://doi.org/10.1109/ITECHA.2017.8101926).

**Resumo executivo:** o artigo apresenta o ESP32, SoC de baixo custo e baixo consumo da Espressif com Wi-Fi, Bluetooth e núcleo Xtensa LX6 de dois núcleos, como sucessor do ESP8266 (o chip do módulo da BW-AF1). Os autores comparam ESP32, ESP8266, TI CC3220 e um módulo XBee em CPU, SRAM, flash, tensão, corrente, interfaces, tamanho e preço. Depois descrevem a organização de memória, os *clocks*, os periféricos e o desenvolvimento com ESP-IDF/FreeRTOS. Como prova prática, constroem um osciloscópio sem fio com o ESP-WROOM-32 e um aplicativo móvel. A taxa de amostragem chega a cerca de 44,5 kHz, o que limita o sinal a cerca de 20 kHz. Concluem que o ESP32 é uma opção de alto custo-benefício para IoT e superior ao ESP8266 [13].

**Análise crítica:**

- **(a) Questão de pesquisa:** o ESP32 é uma plataforma viável e superior às concorrentes (sobretudo ao ESP8266) para dispositivos IoT de baixo custo, e como ele se comporta em uma aplicação real de aquisição e transmissão de dados?
- **(b) Importância:** a escolha do SoC de conectividade define custo, consumo, segurança e ecossistema de um produto conectado. A própria BW-AF1 usa um ESP8266, e o protótipo da Parte 3 usa um ESP32. Comparações como esta orientam a decisão entre um módulo pronto e um projeto próprio (ver Parte 2).
- **(c) Limitações e crítica:** os próprios autores dizem que a banda de cerca de 20 kHz **não serve para um osciloscópio**. A faixa útil do ADC **não começa em 0 V** (a medida começa perto de 0,17 V, e o projeto usou 0,2–1,9 V). Relatam ainda dificuldades de ferramenta (ESP-IDF no Windows via MSYS2; bibliotecas Arduino exigindo adaptação). **Nossa crítica:** a tabela comparativa vem quase toda de *datasheets*, sem medições próprias de consumo, vazão Wi-Fi ou latência. O ADC não foi calibrado nem teve a não linearidade avaliada, o que é decisivo para sensores analógicos como um NTC. O texto também não discute **segurança** (*secure boot*, criptografia de flash), a principal diferença prática entre ESP8266 e ESP32 em um produto de consumo. **Pergunta aos autores:** qual o impacto da pilha Wi-Fi (que roda no núcleo 0 do FreeRTOS) sobre a regularidade (*jitter*) das tarefas de aplicação, e como dividir as tarefas entre os núcleos? No nosso firmware, as tarefas de controle ficam no núcleo 1 justamente por isso.

### Artigo 2: aplicação / estudo de caso (eletrodomésticos IoT, incluindo air fryer)

- **Base:** IEEE Xplore
- **Termos de busca:** `("All Metadata":"replay attack") AND ("All Metadata":"IoT devices") AND ("All Metadata":consumer)`
- **Refinamento:** *Conferences*; ano de publicação = 2024
- **Referência (IEEE):** S. Lazzaro, V. De Angelis, A. M. Mandalari e F. Buccafurri, "Is Your Kettle Smarter Than a Hacker? A Scalable Tool for Assessing Replay Attack Vulnerabilities on Consumer IoT Devices," em *2024 IEEE International Conference on Pervasive Computing and Communications (PerCom)*, Biarritz, França, 2024, pp. 114–124, doi: [10.1109/PerCom59722.2024.10494466](https://doi.org/10.1109/PerCom59722.2024.10494466).

**Resumo executivo:** guias como ENISA e NIST recomendam que dispositivos IoT continuem funcionando pela rede local quando a nuvem falha. Essa comunicação local, porém, costuma ser pouco protegida. O trabalho propõe a ferramenta **REPLIOT**, com módulos de treino, ataque e detecção. Ela captura o tráfego entre o aplicativo e o aparelho, reenvia os pacotes e usa detecção de novidade (*Isolation Forest*, *Elliptic Envelope*, *Local Outlier Factor*) para decidir, sem conhecer o dispositivo, se o ataque funcionou. Em um *testbed* de 41 aparelhos (câmeras, lâmpadas, chaleiras, cafeteiras, **air fryer Cosori**, aspiradores etc.), cerca de metade não tinha comunicação local. Das 20 que tinham, 15 (75%) eram vulneráveis, e a detecção atingiu acurácia de 0,98–1 [14].

**Análise crítica:**

- **(a) Questão de pesquisa:** é possível automatizar ataques de *replay* contra dispositivos IoT de consumo **sem conhecimento prévio** de cada aparelho, e detectar automaticamente se o ataque teve sucesso, em escala e em categorias variadas?
- **(b) Importância:** em aparelhos com **elemento de aquecimento** (chaleiras, fornos, air fryers), um comando reproduzido como "ligar" tem consequência física: risco de incêndio ou dano. Também afeta privacidade e confiança no mercado de casa conectada. O tema liga-se à vulnerabilidade real da Cosori CS158-AF [12] e às decisões de segurança da Parte 3 (token na API e intertravamentos locais no MCU).
- **(c) Limitações e crítica:** os autores apontam que os resultados são um **limite inferior**, porque um ataque que falha não prova que o aparelho é seguro. Os *scripts* de disparo são manuais, o estudo cobre só os dispositivos populares do *testbed* e funções que não podem ser roteirizadas ficam de fora. **Nossa crítica:** a única air fryer do *testbed* (Cosori) **não aparece entre os 20 aparelhos com comunicação local** avaliados no ensaio de *replay*. Assim, o artigo diz pouco sobre fornos e fritadeiras especificamente, e não avalia ataques pelo caminho da nuvem, onde está a vulnerabilidade da Cosori. **Pergunta aos autores:** qual o custo, em memória e latência, das contramedidas sugeridas (*nonce*, *timestamp*, MAC) em SoCs restritos como o ESP8266, e como a vulnerabilidade evolui entre versões de firmware (estudo longitudinal)?

---

# Parte 2 – Abordagem de co-design (opcional)

**Produto em análise:** o forno inteligente da Parte 3, projetado **como produto de mercado** na mesma classe da BW-AF1. A análise segue os fatores da etapa de **Desenvolvimento** da palestra *Design Approaches* [20]: custo, risco, *time-to-market*, OS/firmware/software, escalabilidade e suporte. Também usa os conceitos de requisitos de hardware e software de [18] e [19]. Premissas do grupo para a análise:

- preço ao consumidor na faixa de US$ 90 e meta de **custo da eletrônica abaixo de US$ 10**;
- volume de **dezenas de milhares de unidades/ano**;
- certificação de segurança de eletrodomésticos (**IEC 60335-2-9**: grills, torradeiras e aparelhos de cozimento portáteis, cujo escopo inclui fornos portáteis e, na edição em revisão, *air fryers* [11]) e de radiofrequência (ANATEL/FCC) para o Wi-Fi.

## 2.1 Matriz comparativa de arquiteturas de hardware

| Critério | **Do zero** (PCB própria com MCU + módulo Wi-Fi) | **CoM** (módulo + placa base) | **SBC** (Raspberry Pi etc.) |
|---|---|---|---|
| **1. Custo de desenvolvimento** | Alto: NRE de esquemático, *layout*, protótipos e ensaios de EMC | Médio: só a placa base é projetada | Baixo: placa comercial pronta |
| **2. Risco de desenvolvimento** | Alto: integridade de sinal, EMI e várias revisões de PCB. **Reduzido** aqui por usar um MCU simples e um **módulo de rádio pré-certificado** | Médio: SoC + RAM já validados | Baixo: hardware testado em campo |
| **3. Time-to-market** | Lento: várias revisões de PCB | Moderado: projeto da placa base | Rápido: protótipo funcional imediato |
| **4. OS / Firmware / Software** | BSP e *bootloader* próprios. Para um MCU, porém, o SDK do fabricante (ESP-IDF, STM32Cube) e um RTOS leve resolvem: **inicialização em milissegundos** | BSP pronto do fabricante (Linux/Yocto, Torizon): mais recursos e mais complexidade | SO pronto (Raspberry Pi OS). Boot de dezenas de segundos e risco de corromper o microSD ao tirar da tomada |
| **5. Escalabilidade** | Excelente para alto volume (menor custo unitário) | Boa para médio/alto volume | Baixa: custo unitário elevado |
| **6. Suporte / ecossistema** | SDKs, notas de aplicação e projetos de referência do fabricante do MCU/módulo. Plataformas como Tuya entregam nuvem e app prontos | Suporte comercial do fabricante do CoM, com garantia de longevidade | Comunidade enorme. Disponibilidade sujeita a faltas de estoque e dependência de um único fornecedor |

**Matriz de decisão ponderada** (notas de 1 a 5, maior = melhor para este produto, no estágio de **Desenvolvimento**):

| Critério | Peso | Do zero | CoM | SBC |
|---|:-:|:-:|:-:|:-:|
| Custo de desenvolvimento | 0,15 | 2 | 3 | 5 |
| Risco de desenvolvimento | 0,15 | 2 | 4 | 5 |
| Time-to-market | 0,15 | 2 | 3 | 5 |
| OS/Firmware/Software | 0,15 | 4 | 2 | 2 |
| Escalabilidade | 0,25 | 5 | 2 | 1 |
| Suporte / ecossistema | 0,15 | 4 | 4 | 3 |
| **Total ponderado** | 1,00 | **3,35** | 2,90 | 3,25 |

## 2.2 Recomendação e justificativa

**Opção mais viável: "Do zero"**, entendido como **PCB dedicada com um MCU de baixo custo e um módulo Wi-Fi pré-certificado** (a mesma solução da BW-AF1).

- **O que mais pesou foi a escalabilidade.** Uma air fryer é um produto de alto volume e margem apertada. Um SBC custa várias vezes o orçamento de eletrônica do produto inteiro. Um CoM com Linux é superdimensionado: o aparelho não precisa de MMU, sistema de arquivos nem interface gráfica rica.
- **OS/firmware favorece o MCU.** Um eletrodoméstico precisa responder no instante em que é ligado e suportar ser desligado da tomada a qualquer momento. Um MCU com RTOS inicia em milissegundos e não tem sistema de arquivos para corromper. Uma SBC com Linux leva dezenas de segundos para iniciar e depende de um cartão microSD.
- **O risco do "do zero" é mitigável.** A parte crítica de RF (antena, certificação) vem resolvida no módulo. A eletrônica restante (fonte, relés ou SSR, sensores, display) é de baixa complexidade e tem projetos de referência.
- **Análise de sensibilidade:** a diferença para o SBC é pequena (3,35 × 3,25). Se a escalabilidade pesar só 10%, como num protótipo ou numa prova de conceito (com os demais critérios a 0,18 cada), **o SBC vence**: 3,70 contra 3,08 do CoM e 3,02 do "do zero". Isso confirma a estratégia em duas fases: **validar a lógica em SBC + placa de desenvolvimento (a Parte 3 deste trabalho) e depois migrar para a PCB dedicada**, com requisitos congelados e menos revisões de placa.
- **Quando o CoM seria a melhor escolha:** em um forno *premium* com câmera, reconhecimento de alimentos por IA e tela sensível ao toque grande. Aí Linux, multimídia e longevidade do módulo justificam o custo, com volume médio.

**O que o fabricante adotou:** a BW-AF1 usa exatamente a abordagem recomendada: **placas próprias** (placa base de potência e placa de controle) com um **MCU sem marcação** e o **módulo TYWE3S** da plataforma Tuya [1], [3]. Impactos observados nessa escolha:

- *Desenvolvimento:* o fabricante herdou nuvem, aplicativo e protocolo (TuyaMCU) prontos, reduzindo o *time-to-market*. Em troca, fica dependente do ecossistema de terceiros. A integração com Google Home, por exemplo, ficou incompleta [1].
- *Produção (cadeia de suprimentos):* a família trocou de módulo ao longo do tempo. O sucessor BH-AF2 usa o WBR3 [5], e o próprio "TYWE3S" ganhou uma revisão com ESP8285 e pinagem diferente [15]. O uso de módulos com interface padronizada (UART + TuyaMCU) é o que torna essas trocas possíveis sem refazer o MCU principal.
- *Pós-venda:* o firmware mais novo do módulo já vinha imune ao Tuya-Convert [1], o que mostra que o fornecedor da plataforma corrige falhas ao longo da vida do produto. Por outro lado, a vida útil das funções "smart" passa a depender da manutenção da nuvem do fornecedor.

## 2.3 Discussão crítica: placas de desenvolvimento no produto final

Arduino e Raspberry Pi **não são adequados como eletrônica final** deste produto:

1. **Robustez ambiental:** a Raspberry Pi 3B+ é especificada para operar entre **0 e 50 °C** [16], dentro de um aparelho cuja câmara chega a 200 °C. Também não há *conformal coating* nem projeto térmico para esse ambiente.
2. **Conectores e montagem:** pinos *header*, *jumpers* e cartão microSD soltam com vibração (ventoinha) e ciclos térmicos. Um produto usa conectores travados ou componentes soldados.
3. **Custo unitário em escala:** uma SBC custa várias vezes o orçamento de eletrônica do produto. Placas Arduino trazem itens desnecessários (conversor USB, *headers*, LEDs, regulador linear).
4. **Cadeia de suprimentos:** o produto fica dependente de um único fornecedor e de seus ciclos de produção. A RPi 3B+ teve a vida de produção estendida por anúncio do fabricante [16], o que mostra que a disponibilidade é decisão de terceiros.
5. **Certificação e segurança elétrica:** o conjunto precisa passar em ensaios de segurança (IEC 60335) e EMC como produto. O *layout* de uma placa genérica não foi feito para a fonte, o isolamento e as distâncias de escoamento do aparelho.
6. **Software:** boot lento, risco de corromper o cartão em queda de energia e superfície de ataque maior (Linux completo, SSH) sem necessidade.

**Onde elas são excelentes:** no **estágio de prototipagem/PoC**, para validar rapidamente a lógica de controle, o protocolo, a HMI e o registro de dados com componentes de bancada. É exatamente o uso da Parte 3. O código foi estruturado para essa migração: o **núcleo de controle é C++ portável** (`lib/forno_core`) e passaria sem alterações para o MCU da PCB final.

---

# Parte 3 – Projeto e implementação (Tema 3: Forno Inteligente)

## 3.1 Problema e requisitos

Projetar o sistema de controle e monitoramento de um forno elétrico inteligente (air fryer) com **duas plataformas**: um microcontrolador para o tempo real e um Linux embarcado para alto nível, comunicando-se por um protocolo definido pelo grupo.

**Requisitos funcionais**

| ID | Requisito | Onde é atendido |
|---|---|---|
| RF-01 | Configurar temperatura (40–230 °C) e tempo (1–60 min) | HMI web + `START`/`SET` |
| RF-02 | Iniciar, pausar, retomar e interromper o processo | `START`/`PAUSE`/`RESUME`/`STOP` |
| RF-03 | Manter a temperatura desejada por estratégia de controle | PID com anti-windup ou liga-desliga com histerese (ESP32) |
| RF-04 | Medir a temperatura com sensor adequado | DS18B20 (1-Wire) ou termopar K + MAX6675 (SPI) |
| RF-05 | Acionar o aquecedor por circuito de potência | SSR *zero-cross*, saída proporcional no tempo |
| RF-06 | Controlar a ventilação | MOSFET + PWM 25 kHz, perfil por estado |
| RF-07 | Indicar o estado de operação | HMI web, LCD I2C opcional, LED e buzzer no ESP32 |
| RF-08 | Registrar o comportamento térmico | CSV por ciclo no microSD da RPi |
| RF-09 | Pausar automaticamente com o cesto aberto | chave do cesto (GPIO32) |
| RF-10 | Parada de emergência local, independente do Linux | botão com interrupção (GPIO33) |

**Requisitos não funcionais**

| ID | Requisito |
|---|---|
| RNF-01 | Período de controle determinístico de 1 s (`vTaskDelayUntil`) e aquisição a 2 Hz |
| RNF-02 | Corte do aquecedor em até 20 ms após cesto aberto ou falha (tarefa de maior prioridade) |
| RNF-03 | Segurança autônoma no MCU: sobretemperatura, falha de sensor, aquecimento ineficaz e *watchdog* funcionam **mesmo sem a RPi** |
| RNF-04 | Enlace supervisionado: *heartbeat* da RPi (2 s) e detecção de perda de telemetria (3 s) |
| RNF-05 | Todo comando recebe confirmação (ACK) com motivo de recusa |
| RNF-06 | HMI funciona **offline**, sem CDN nem internet |
| RNF-07 | Serviço reinicia sozinho em caso de falha (systemd) |
| RNF-08 | Escrita no microSD com compromisso entre desgaste e perda de dados (`fsync` a cada 10 linhas) |

## 3.2 Arquitetura proposta e justificativa

![Diagrama de blocos](Projeto_AirFryer/meu-projeto-embarcados/docs/img/arquitetura_blocos.png)

**Justificativa da divisão dual-platform:**

- **Determinismo onde importa.** Linux é um sistema de propósito geral, com escalonamento não determinístico, *page faults* e escrita em cartão SD. Uma pausa de centenas de milissegundos é aceitável para a HMI, mas não para cortar o aquecedor com o cesto aberto. O ESP32 com FreeRTOS garante períodos fixos e prioridades preemptivas.
- **Segurança por isolamento de falhas.** Se a RPi travar, reiniciar ou perder a energia do cartão, o ESP32 **continua o ciclo com segurança**: ele é o dono do temporizador e das proteções, e o botão de emergência é local. O caminho inverso também vale: um *bug* na HMI não consegue ligar o aquecedor fora dos limites, porque o MCU valida faixas e estados de novo.
- **Cada plataforma faz o que faz melhor.** A RPi entrega rede, servidor web, sistema de arquivos e serviços com pouco código. O ESP32 entrega periféricos de tempo real (PWM/LEDC, 1-Wire, interrupções) e baixo consumo.
- **Caminho para produto.** O núcleo de controle portável é o mesmo que iria para o MCU da PCB final (Parte 2). A RPi faz o papel que, no produto, seria do módulo Wi-Fi e da nuvem.

## 3.3 Divisão de funções: microcontrolador × Linux embarcado

| Responsabilidade | ESP32 (FreeRTOS) | Raspberry Pi (Linux) |
|---|:-:|:-:|
| Aquisição do sensor em tempo real (1-Wire DS18B20 ou SPI MAX6675) | `tarefaSensor` | |
| Geração dos sinais dos atuadores (SSR proporcional no tempo, PWM da ventoinha) | `tarefaAquecedor`, LEDC | |
| Malha de controle crítica (PID ou liga-desliga) e máquina de estados | `tarefaControle` | |
| Restrições de tempo real e intertravamentos (cesto, sobretemperatura, *runaway*, WDT, emergência) | `tarefaControle`, `tarefaAquecedor` | |
| Periféricos digitais locais (LED, buzzer, botões) | `tarefaSinalizacao`, ISR | |
| Interface com o usuário e supervisão | | HMI web (Flask), LCD I2C |
| Processamento e visualização dos dados | | gráfico em tempo real, métricas (`grafico_log.py`) |
| Armazenamento persistente (logs CSV no microSD) | | `RegistradorCSV` |
| Aplicações de alto nível com processos, *threads* e serviços | | *threads* + serviço systemd |
| Comunicação com sistemas externos | | API REST/JSON (HTTP) |

## 3.4 Hardware

O **esquemático completo** está em [`docs/esquematico.pdf`](Projeto_AirFryer/meu-projeto-embarcados/docs/esquematico.pdf), com 5 folhas: blocos, sensores e atuadores, interligação ESP32 ↔ RPi, potência e bancada, pinagem e BOM.

![Sensores e atuadores](Projeto_AirFryer/meu-projeto-embarcados/docs/img/esquema_controle.png)

![Interligação ESP32 ↔ Raspberry Pi](Projeto_AirFryer/meu-projeto-embarcados/docs/img/esquema_interligacao.png)

**Decisões de hardware**

- **Sensor:** o DS18B20 mede só até **+125 °C** [17], enquanto uma air fryer opera até cerca de 200 °C. Por isso o firmware tem **três variantes**: `esp32dev` (DS18B20, setpoint limitado a 110 °C e corte a 120 °C, para bancada); `esp32dev_termopar` (termopar K + MAX6675, até 230 °C, faixa real); e `esp32dev_simulado` (sensor virtual: o modelo térmico roda no ESP32, para demonstrar a malha fechada só com LEDs).
- **Aquecedor:** **SSR com detecção de zero** acionado por um transistor. Como o SSR só comuta na passagem por zero da rede, a potência é modulada por **saída proporcional no tempo** (janela de 2 s, resolução de 20 ms), em vez de PWM rápido. Em bancada, um LED no GPIO26 mostra o ciclo de trabalho.
- **Ventoinha:** MOSFET de nível lógico com PWM de **25 kHz**, acima da faixa audível, e diodo de roda-livre.
- **Segurança em camadas:** no produto, o termofusível e a chave do cesto ficam **em série com a carga**, independentes de software. No firmware: sobretemperatura, falha de sensor, aquecimento ineficaz, *watchdog* e emergência por ISR. No Linux: validação dos comandos e token opcional (folha 4 do esquemático).
- **Níveis lógicos:** ESP32 e RPi são de 3,3 V, então a UART é ligada direto (TX↔RX cruzados e GND comum). Para o LCD I2C com *pull-ups* de 5 V é preciso conversor de nível.

## 3.5 Firmware do ESP32 (FreeRTOS)

Código em [`src/esp32_firmware`](Projeto_AirFryer/meu-projeto-embarcados/src/esp32_firmware), com framework Arduino-ESP32 (FreeRTOS/ESP-IDF por baixo) e PlatformIO.

**Tarefas e comunicação entre tarefas**

| Tarefa | Núcleo | Prioridade | Período | Função |
|---|:-:|:-:|---|---|
| `tarefaAquecedor` | 1 | 5 | 20 ms | saída proporcional no tempo do SSR; **intertravamento rápido** (cesto/FALHA) |
| `tarefaControle` | 1 | 4 | 1 s (`vTaskDelayUntil`) | dona do `ControladorForno`: FSM + PID, ventoinha, eventos, telemetria. Atende comandos **imediatamente** enquanto espera o próximo período |
| `tarefaSensor` | 1 | 3 | 500 ms | conversão assíncrona do DS18B20 (11 bits / 375 ms), rejeição do valor de *power-on* (85 °C) e de saltos implausíveis |
| `tarefaComunicacao` | 0 | 2 | evento | UART2: monta linhas, interpreta JSON, envia ACKs e telemetria |
| `tarefaSinalizacao` | 0 | 1 | 50 ms | LED de status (padrão por estado) e bipes |
| ISR `isrBotaoParada` | — | — | borda | parada de emergência (`xQueueSendFromISR`, *debounce* de 300 ms) |

O IPC usa **filas** (comandos e respostas), **caixas postais** (`xQueueOverwrite` para a última leitura do sensor e a última telemetria), **notificação de tarefa** (controle → comunicação) e *spinlock* (`portENTER_CRITICAL`) para as variáveis leves. O **Task Watchdog** (5 s) supervisiona sensor, controle e aquecedor.

**Máquina de estados**

```mermaid
stateDiagram-v2
    [*] --> OCIOSO
    OCIOSO --> PREAQUECENDO: START (faixas válidas, cesto fechado)
    PREAQUECENDO --> COZINHANDO: T >= SP - 5 °C
    PREAQUECENDO --> PAUSADO: cesto aberto / PAUSE
    COZINHANDO --> PAUSADO: cesto aberto / PAUSE
    PAUSADO --> PREAQUECENDO: cesto fechado / RESUME
    PAUSADO --> COZINHANDO: cesto fechado / RESUME
    COZINHANDO --> RESFRIANDO: tempo esgotado / STOP
    PREAQUECENDO --> RESFRIANDO: STOP
    PAUSADO --> RESFRIANDO: STOP
    RESFRIANDO --> OCIOSO: T <= 60 °C ou 120 s
    OCIOSO --> FALHA: proteção
    PREAQUECENDO --> FALHA: proteção
    COZINHANDO --> FALHA: proteção
    PAUSADO --> FALHA: proteção
    RESFRIANDO --> FALHA: proteção
    FALHA --> OCIOSO: RESET (causa eliminada)
```

*Proteção* corresponde a: sobretemperatura (≥ 250 °C, ou 120 °C com DS18B20), 3 leituras inválidas do sensor, potência ≥ 90% por 2 min sem subir 2 °C ("aquecimento ineficaz", como a proteção *thermal runaway* das impressoras 3D) ou botão de emergência. O temporizador **só conta em COZINHANDO**: pausas e preaquecimento não consomem o tempo de preparo. Se o resfriamento terminar pelo tempo máximo (120 s) com o forno ainda quente, a ventoinha **continua ligada em OCIOSO** até 60 °C (histerese de 10 °C), para retirar o calor residual.

**Controle:** PID discreto (Ts = 1 s) com **derivada sobre a medição**, que evita o pico derivativo quando o usuário muda o setpoint, filtro de 1ª ordem na derivada (τ = 4 s) e **anti-windup por integração condicional**. Ganhos padrão: Kp = 4 %/°C, Ki = 0,04 %/(°C·s), Kd = 20 %·s/°C. Foram sintonizados por varredura no modelo térmico (`pc/`) e **devem ser reajustados no hardware real**, por exemplo com um ensaio em degrau. O modo **liga-desliga** (histerese configurável) pode ser escolhido em tempo de execução por `CONFIG`, para comparar as estratégias.

**Verificação:** o **mesmo código** de `lib/forno_core` compila no PC. São **107 verificações unitárias** (`make -C src/esp32_firmware/pc test`) cobrindo PID, transições da FSM, validações, proteções, protocolo e uma malha fechada com o modelo térmico. O firmware completo foi **compilado e linkado** com o *toolchain* oficial (xtensa-esp32-elf GCC 8.4 + Arduino-ESP32 2.0.17) nas três variantes, sem avisos com `-Wall -Wextra`:

| Variante | text | data | bss |
|---|--:|--:|--:|
| `esp32dev` (DS18B20) | 223 545 B | 73 744 B | 5 849 B |
| `esp32dev_termopar` | 220 145 B | 73 712 B | 5 785 B |
| `esp32dev_simulado` | 221 053 B | 73 728 B | 5 865 B |

O programa ocupa cerca de 23% da partição de aplicação padrão (1,25 MB).

## 3.6 Software da Raspberry Pi

Código em [`src/rpi_software`](Projeto_AirFryer/meu-projeto-embarcados/src/rpi_software), em Python 3 com `pyserial` e Flask. Um único processo roda várias *threads*: **enlace serial** (RX com reconexão automática), ***heartbeat*** (`PING` a cada 2 s), **supervisor** (marca o ESP32 como *offline* se a telemetria parar por mais de 3 s), **LCD** opcional e **servidor web**. O serviço é gerenciado pelo **systemd** (`forno-hmi.service`, com `Restart=always`).

![HMI web](Projeto_AirFryer/meu-projeto-embarcados/docs/img/hmi_web.png)

*HMI web servida pela RPi (captura durante o ensaio da seção 3.8): temperatura, estado, tempo restante, potência, gráfico em tempo real, eventos e logs para download. Não usa bibliotecas externas e funciona sem internet.*

**API REST:** `GET /api/estado`, `POST /api/comando` (espera o ACK do ESP32 e devolve o motivo da recusa), `GET /api/logs` e `GET /api/logs/<arquivo>`. Se a variável `FORNO_TOKEN` estiver definida, todo comando exige o cabeçalho `X-Token`.

**Log CSV no microSD:** um arquivo por ciclo (`log_AAAAMMDD_HHMMSS.csv`), aberto quando o forno sai de OCIOSO e fechado quando volta. Cada linha é descarregada com `flush` e, a cada 10 linhas, com `fsync`, para limitar o desgaste do cartão e a perda de dados em queda de energia. Colunas:

`data_hora, t_esp32_ms, seq, estado, temp_atual_c, setpoint_c, potencia_pct, status_heater, fan_speed_pct, tempo_restante_s, tempo_total_s, cesto, link, modo, falha`

O campo `seq` permite detectar **perda de pacotes** na UART, contabilizada pelo registrador.

## 3.7 Protocolo de comunicação (UART + JSON)

**Escolha: UART 3,3 V, 115200 bps, 8N1, um objeto JSON por linha (`\n`)**.

| Opção | Por que não (ou por que sim) |
|---|---|
| **UART** (escolhida) | Ponto a ponto e *full-duplex*: o ESP32 envia telemetria **espontaneamente**, sem *polling*. Os dois lados têm UART de hardware e o mesmo nível lógico (3,3 V), então bastam 3 fios. O tráfego é fácil de inspecionar com um adaptador USB-TTL. A banda é folgada: cerca de 220 B/s de telemetria, menos de 2% de 115200 bps |
| I2C | Mestre-escravo: a RPi teria de consultar o ESP32 periodicamente. Sensível a capacitância e ruído, e o *clock stretching* da RPi tem limitações conhecidas |
| SPI | Também mestre-escravo e com mais fios. A vazão alta é desnecessária para 1 Hz |
| Ethernet / Wi-Fi | Depende de pilha de rede e infraestrutura, com mais latência variável e superfície de ataque, sem ganho para duas placas lado a lado |

**Por que JSON por linha:** é legível em um monitor serial, fácil de estender (campos novos não quebram o receptor) e tem bibliotecas maduras dos dois lados (ArduinoJson e o `json` do Python). O enquadramento é trivial (`\n`), e linhas malformadas ou com mais de 255 bytes são descartadas com resposta de erro. *Limitação consciente:* não há CRC. Em cabos curtos o risco é baixo, e o JSON inválido já é rejeitado. Para cabos longos ou ambientes ruidosos, recomenda-se acrescentar um campo `crc` (CRC-16) ou migrar para um enquadramento binário como o TuyaMCU da Parte 1.

**Mensagens**

```jsonc
// ESP32 -> RPi: telemetria (1 Hz)
{"temp_atual":185.5,"setpoint":200,"status_heater":1,"fan_speed":80,"estado":"COZINHANDO",
 "potencia":63.2,"tempo_restante_s":512,"tempo_total_s":900,"cesto":1,"falha":"","modo":"PID",
 "link":1,"seq":1234,"t_ms":456789}

// RPi -> ESP32: comandos
{"comando":"START","tempo_min":15,"temp_target":200}
{"comando":"SET","temp_target":190}                      // ajusta durante o preparo (tempo_min opcional)
{"comando":"PAUSE"}  {"comando":"RESUME"}  {"comando":"STOP"}  {"comando":"RESET"}
{"comando":"CONFIG","modo":"LIGA_DESLIGA","histerese":3,"kp":4,"ki":0.04,"kd":20,"ventoinha":80}
{"comando":"PING"}   {"comando":"STATUS"}                // heartbeat / telemetria imediata

// ESP32 -> RPi: confirmação de TODO comando
{"ack":"START","ok":true}
{"ack":"START","ok":false,"erro":"cesto_aberto"}
```

Códigos de erro: `temp_fora_da_faixa`, `tempo_fora_da_faixa`, `estado_invalido`, `em_falha`, `cesto_aberto`, `parametro_invalido`, `comando_desconhecido`, `json_invalido` e `fila_cheia`.

```mermaid
sequenceDiagram
    participant U as Usuário (navegador)
    participant R as Raspberry Pi (forno_hmi)
    participant E as ESP32 (FreeRTOS)
    U->>R: POST /api/comando {START, 200 °C, 15 min}
    R->>R: valida faixas (defesa em profundidade)
    R->>E: {"comando":"START","temp_target":200,"tempo_min":15}
    E->>E: tarefaComunicacao → fila → tarefaControle valida estado/cesto
    E-->>R: {"ack":"START","ok":true}
    R-->>U: 200 {"ok":true}
    loop a cada 1 s
        E-->>R: telemetria JSON (seq n)
        R->>R: atualiza HMI e grava linha no CSV (microSD)
    end
    loop a cada 2 s
        R->>E: {"comando":"PING"}
        E-->>R: {"ack":"PING","ok":true}
    end
    Note over E: se a RPi parar de responder, o ESP32<br/>conclui o ciclo e mantém as proteções (link = 0)
```

## 3.8 Resultados

### Testes automatizados

| Conjunto | Resultado |
|---|---|
| Núcleo C++ no PC (PID, FSM, proteções, protocolo, malha fechada) | **107/107 verificações** |
| Python (protocolo, registrador, núcleo, integração com o simulador via porta serial virtual) | **27/27 testes** (`pytest`) |
| Compilação cruzada do firmware (3 variantes) | **OK**, sem avisos |

### Ensaio ponta a ponta em *Software-in-the-Loop* (SIL)

> **Transparência:** os resultados desta seção foram obtidos **sem hardware**. O simulador `src/esp32_firmware/pc/sil_forno` executa no PC **o mesmo código de controle, FSM e protocolo do firmware**, com um **modelo térmico de 4ª ordem** da air fryer (elemento, ar, alimento e sensor; ~1,7 kW; carga de 500 g a 5 °C) no lugar do hardware. Ele expõe uma **porta serial virtual** à qual o software da RPi se conecta exatamente como faria com a UART real. O arquivo [`data/log_temperatura.csv`](Projeto_AirFryer/meu-projeto-embarcados/data/log_temperatura.csv) foi **gravado pelo próprio `forno_hmi`** nesse ensaio, em **tempo real**. Os parâmetros do modelo são estimativas de ordem de grandeza e não foram identificados em um aparelho real. **Os números abaixo validam a lógica e a integração, não o desempenho térmico de um forno físico.**

Roteiro do ensaio: `START 200 °C / 15 min` → preaquecimento → cozimento → **cesto aberto por 20 s** no meio do preparo ("chacoalhar as batatas") → fim do tempo → resfriamento.

![Resultado do ensaio SIL](Projeto_AirFryer/meu-projeto-embarcados/docs/img/resultado_sil.png)

| Métrica | Valor no ensaio SIL | Observação |
|---|---|---|
| Preaquecimento (25 °C → 195 °C, com 500 g de alimento a 5 °C) | **263 s** (4 min 23 s) | potência a 100% até cerca de 180 °C; o PID reduz perto do alvo |
| Sobressinal máximo durante o cozimento | **1,5 °C** (máx. 201,5 °C) | derivada na medição + anti-windup |
| Erro RMS em regime | **0,44 °C** (máx. 1,5 °C) | exclui os 2 min iniciais e 90 s após a pausa |
| Potência média em regime | **70 %** | cerca de 30% de margem para rejeitar perturbações |
| Cesto aberto por 20 s | queda até **139,8 °C** | aquecedor e ventoinha desligados; tempo congelado |
| Recuperação após fechar o cesto (até SP − 2 °C) | **87 s** | retomada automática pelo ESP32, sem ação da RPi |
| Tempo contado em COZINHANDO | **900 amostras = 900 s** | exatamente os 15 min pedidos; pausa (20 s) e preaquecimento não contam |
| Resfriamento | 120 s, terminou em 100,8 °C | limite de 120 s; a ventoinha continua em OCIOSO até 60 °C |
| Duração total do ciclo registrado | 21,7 min, 1304 linhas no CSV | 1 linha por segundo |
| Perda de pacotes UART (campo `seq`) | **0** | |

**Leitura dos resultados:**

- **A integração dual-platform funcionou de ponta a ponta.** O comando partiu da API da RPi, o ACK voltou do controlador, a telemetria chegou a 1 Hz sem perdas e o CSV foi aberto e fechado automaticamente com o ciclo.
- **O PID manteve a temperatura com erro abaixo de 1 °C em regime e sobressinal pequeno, mesmo com a carga térmica do alimento.** A abertura do cesto provocou a perturbação esperada: o aquecedor foi cortado, o tempo congelou e a temperatura se recuperou sem *overshoot* relevante.
- **O preaquecimento poderia ser mais curto.** A aproximação final (180 → 195 °C) é lenta porque o termo integral parte de zero. A seção 3.10 propõe *feedforward*.

### Roteiro de ensaio em hardware (a preencher após a montagem)

| # | Ensaio | Resultado esperado | Obtido |
|---|---|---|---|
| H1 | Ligar ESP32 + RPi; abrir `http://<ip-da-rpi>:8080` | indicadores "serial", "ESP32" e "RPi→ESP32" verdes | |
| H2 | `START` 60 °C / 2 min com DS18B20 e resistor 10 Ω em 12 V | PREAQUECENDO → COZINHANDO; LED/SSR modulando | |
| H3 | Retirar o *jumper* do cesto durante o preparo | PAUSADO em até 1 s; aquecedor desliga em até 20 ms (osciloscópio no GPIO26) | |
| H4 | Pressionar o botão de emergência | FALHA `PARADA_EMERGENCIA`; buzzer; RESET pela HMI libera | |
| H5 | Desconectar o DS18B20 | FALHA `SENSOR` após 3 leituras inválidas | |
| H6 | Desligar a RPi no meio do preparo | ESP32 conclui o ciclo; `link = 0` na telemetria | |
| H7 | Comparar PID × liga-desliga (`CONFIG`) | registrar sobressinal e oscilação no CSV | |

## 3.9 Como reproduzir

**Ensaio SIL no PC (sem hardware; Linux ou WSL):**
```bash
pip install pyserial flask matplotlib pytest
make -C src/esp32_firmware/pc test                 # 107 verificações do núcleo
(cd src/rpi_software && python3 -m pytest -q)      # 27 testes Python
src/rpi_software/tools/roda_sil.sh 20              # ciclo completo acelerado 20x (~1 min)
# tempo real: roda_sil.sh 1 ; HMI em http://127.0.0.1:18080 durante o ensaio
```

**ESP32 (PlatformIO):**
```bash
cd src/esp32_firmware
pio run -e esp32dev -t upload          # DS18B20 (ou -e esp32dev_termopar / -e esp32dev_simulado)
pio device monitor                     # logs de depuração pela USB (UART0)
```

**Raspberry Pi (Raspberry Pi OS Bookworm):**
```bash
cd src/rpi_software
sudo ./instalar_rpi.sh && sudo reboot  # habilita UART/I2C, cria o venv e instala o serviço
journalctl -u forno-hmi -f             # acompanhar o serviço
# execução manual:  python3 -m forno_hmi --porta /dev/serial0 --temp-max-ui 110 [--lcd]
```

**Regenerar o esquemático e as figuras:** `python3 docs/gerar_esquematico.py && python3 docs/gerar_figura_produto.py`.

## 3.10 Limitações e próximos passos

- **Validação em hardware pendente** (ensaios H1–H7). Os ganhos do PID e os parâmetros do modelo devem ser **identificados no forno real** (ensaio em degrau e sintonia), e o atraso de leitura do DS18B20 (encapsulamento TO-92) é maior que o de um termopar exposto.
- **O preaquecimento poderia ser mais rápido** com *feedforward* ou pré-carga do integrador. O PID atual reduz a potência perto do alvo e alonga a aproximação final.
- **Protocolo sem CRC nem autenticação** no enlace UART (aceitável dentro do gabinete). A API web tem só um token simples: em rede aberta, use TLS (proxy reverso) e autenticação de usuário.
- **Calibração do sensor** e compensação da junta fria (o MAX6675 já compensa) não foram avaliadas.
- **Persistência de receitas** e atualização OTA do ESP32 pela RPi (por exemplo, via `esptool` pela própria UART) ficam como evolução natural.
- Como discutido na Parte 2, o caminho para produto é migrar o núcleo `forno_core` para uma **PCB dedicada** com MCU e módulo Wi-Fi certificado.

---

## Referências

[1] blakadder, "BlitzWolf BW-AF1 Smart Air Fryer Review," blakadder.com, s.d. Disponível em: https://blakadder.com/blitzwolf-air-fryer/

[2] blakadder, "Tasmotize the BlitzWolf Smart Air Fryer," blakadder.com, s.d. Disponível em: https://blakadder.com/tasmotize-blitzwolf-air-fryer/

[3] p.kaczmarek2, "OpenBeken on BW-AF1 fryer with WiFi – interior, TYWE3S/WB3S, configuration," Elektroda.com, s.d. Disponível em: https://www.elektroda.com/news/news3958909.html

[4] Tuya Inc., "TYWE3S Module Datasheet," Tuya Developer, versão 20210525. Disponível em: https://developer.tuya.com/en/docs/iot/wifie3smodule?id=K9605ua1cx9tv

[5] p.kaczmarek2, "BlitzWolf BH-AF2 – WiFi smart fat-free fryer with mobile app" (teardown), Elektroda.com. Disponível em: https://www.elektroda.com/news/news3862336.html

[6] Hangzhou AiXiangJi Technology, "TYWE3S Wi-Fi Module User Manual" (FCC). Disponível em: https://usermanual.wiki/Hangzhou-AiXiangJi-Technology/TYWE3S

[7] Tasmota, "TuyaMCU" e "Tuya Protocols" (documentação do protocolo serial MCU ↔ módulo, quadro 0x55AA e *checksum* módulo 256). Disponível em: https://tasmota.github.io/docs/TuyaMCU/ ; ver também a Tuya MCU SDK Arduino Library (9600/115200 bps): https://github.com/tuya/tuya-wifi-mcu-sdk-arduino-library

[8] Espressif Systems, "ESP8266EX Datasheet," v7.0, 2023. Disponível em: https://www.espressif.com/sites/default/files/documentation/0a-esp8266ex_datasheet_en.pdf

[9] Espressif Systems, "ESP8266EX — overview" (CPU Tensilica L106 até 160 MHz, suporte a RTOS). Disponível em: https://www.espressif.com/en/products/socs/esp8266

[10] Xiaomi, "Xiaomi Smart Air Fryer 6.5L" (controle de temperatura por NTC). Disponível em: https://www.mi.com/global/product/xiaomi-smart-air-fryer-6-5-liter/

[11] IEC, "IEC 60335-2-9:2019 — Household and similar electrical appliances – Safety – Part 2-9: Particular requirements for grills, toasters and similar portable cooking appliances." Disponível em: https://webstore.iec.ch/publication/61318 ; escopo da edição em revisão (inclui *portable air fryers*): https://standardsdevelopment.bsigroup.com/projects/2025-04003

[12] Cisco Talos, "TALOS-2020-1217 / CVE-2020-28593 — Cosori Smart 5.8-Quart Air Fryer CS158-AF configuration server code execution vulnerability," 2021. Disponível em: https://talosintelligence.com/vulnerability_reports/TALOS-2020-1217

[13] A. Maier, A. Sharp e Y. Vagapov, "Comparative analysis and practical implementation of the ESP32 microcontroller module for the internet of things," em *2017 Internet Technologies and Applications (ITA)*, Wrexham, UK, 2017, pp. 143–148, doi: 10.1109/ITECHA.2017.8101926.

[14] S. Lazzaro, V. De Angelis, A. M. Mandalari e F. Buccafurri, "Is Your Kettle Smarter Than a Hacker? A Scalable Tool for Assessing Replay Attack Vulnerabilities on Consumer IoT Devices," em *2024 IEEE International Conference on Pervasive Computing and Communications (PerCom)*, Biarritz, França, 2024, pp. 114–124, doi: 10.1109/PerCom59722.2024.10494466.

[15] p.kaczmarek2, "TYWE3S with ESP8285 — different pinout" (nova revisão do módulo), Elektroda.com, s.d. Disponível em: https://www.elektroda.com/rtvforum/topic4017662.html

[16] Raspberry Pi Ltd, "Raspberry Pi 3 Model B+ — product brief" e página do produto (temperatura de operação 0–50 °C; vida de produção). Disponível em: https://www.raspberrypi.com/products/raspberry-pi-3-model-b-plus/

[17] Analog Devices/Maxim Integrated, "DS18B20 Programmable Resolution 1-Wire Digital Thermometer" (faixa −55 °C a +125 °C). Disponível em: https://www.analog.com/en/products/ds18b20.html ; "MAX6675 Cold-Junction-Compensated K-Thermocouple-to-Digital Converter (0 °C to +1024 °C)": https://www.analog.com/en/products/max6675.html

[18] E. A. Lee e S. A. Seshia, *Introduction to Embedded Systems — A Cyber-Physical Systems Approach*, 2ª ed., MIT Press, 2017.

[19] M. Wolf, *Computers as Components: Principles of Embedded Computing System Design*, Morgan Kaufmann, 2022.

[20] G. Fernandes, "Design Approaches" (palestra), Toradex Brasil; e Capítulo 10, "Requisitos de Hardware e Software". Material de apoio da disciplina SEL0337 no e-Disciplinas.
