# VitaPort Relay

Cross-platform C++17 TCP relay server with UPnP IGD auto port-forwarding and multi-slot rooms (2..16 slots) for PS Vita J2ME ports.

Кроссплатформенный TCP-ретранслятор на C++17 с поддержкой UPnP IGD и комнат со слотами (2..16 слотов) для портов J2ME-игр на PS Vita.

## Building / Сборка

**Windows (MinGW-w64):**
```powershell
g++ -std=c++17 -O2 -Wall -Wextra main.cpp -o vitaport_relay.exe -lws2_32 -static
```

**Linux:**
```bash
g++ -std=c++17 -O2 -Wall -Wextra main.cpp -o vitaport_relay
```

## Usage / Запуск
Default port 7777, or pass a custom port as the first argument / Порт по умолчанию 7777, либо укажите свой порт первым аргументом:
```bash
./vitaport_relay 8888
```