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

## 🤖 Development & AI Transparency

All source code in this repository was generated with the assistance of multiple AI models. My role as the repository author is to define the tasks and requirements, assemble the implementation, and test the result on real PS Vita hardware.

## Libraries and licenses

| Library / component | Licence | Usage |
|---|---|---|
| C++ standard library | Supplied by the compiler/platform toolchain | Cross-platform socket and string handling |
| UPnP IGD implementation | Original implementation in this repository; no third-party UPnP library | Automatic router port mapping |
| VitaSDK | Not required | This relay is a standard Windows/Linux server |
| vitaGL/FluxGL | Not used | No Vita graphics dependency |
| SDL2 | Not used | No SDL dependency |

No game assets or proprietary Vita libraries are shipped in this repository.

## Licence

The project source is licensed under the GNU General Public License v3.0 or later. See [LICENSE](LICENSE).