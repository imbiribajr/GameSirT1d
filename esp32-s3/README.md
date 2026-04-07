# ESP32-S3 GamerSir T1d Bridge

Base inicial para conectar um `GamerSir T1d` via Bluetooth, decodificar os
relatorios do controle e depois integrar esse estado aos jogos no FPGA.

## Estrutura atual

- `main/app_main.c`: inicializacao minima do firmware
- `main/board_config.h`: parametros basicos do alvo Bluetooth
- `main/controller_state.*`: estado normalizado do controle
- `main/t1d_ble_host.*`: ponto de entrada para scanner, conexao e parser BLE

## Estado atual

O projeto foi limpo para remover a aplicacao anterior de OBD-II.
Nesta etapa, a base ficou reduzida ao que interessa para a integracao do
controle:

- loop principal simples
- estado de botoes/eixos pronto para consumo por jogos
- modulo dedicado para a futura conexao BLE do `T1d`

O scanner BLE, o processo de pareamento e a decodificacao dos relatorios HID
ainda nao foram implementados.

## Proxima ordem recomendada

1. habilitar Bluetooth no `sdkconfig`
2. implementar scanner BLE filtrando o `GameSir T1d`
3. capturar os relatorios recebidos do controle
4. mapear bytes para botoes, gatilhos e analógicos
5. expor o estado decodificado para a camada dos jogos
