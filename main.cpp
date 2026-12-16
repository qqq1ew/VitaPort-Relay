// Cross-platform TCP Room/Relay Server with UPnP IGD auto port-forwarding
// for Clone 3D PS Vita and future J2ME/Vita ports (Windows & Linux, C++17).

#ifdef _WIN32
  #define _WINSOCK_DEPRECATED_NO_WARNINGS
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
  using sock_t = SOCKET;
  constexpr sock_t kInvalidSock = INVALID_SOCKET;
  inline void closeSock(sock_t s) { closesocket(s); }
  inline int lastNetErr() { return WSAGetLastError(); }
#else
  #include <arpa/inet.h>
  #include <fcntl.h>
  #include <netdb.h>
  #include <netinet/in.h>
  #include <sys/select.h>
  #include <sys/socket.h>
  #include <unistd.h>
  using sock_t = int;
  constexpr sock_t kInvalidSock = -1;
  inline void closeSock(sock_t s) { close(s); }
  inline int lastNetErr() { return errno; }
#endif

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

// Protocol:
// Control frames before pairing (newline-terminated ASCII):
//   HOST <GAME_ID> [SLOTS]   (SLOTS optional, default 2, range 2..16)
//   JOIN <GAME_ID>
// Server replies:
//   WAIT\n   (waiting for remaining slots to fill)
//   GO\n     (room full, raw game byte-stream relay starts immediately)
//   NONE\n   (no open room waiting for JOIN)

struct Client {
    sock_t fd = kInvalidSock;
    bool paired = false;
    int roomId = -1;
    int slot = -1;
    std::string ctrlBuf;
};

struct Room {
    int id = 0;
    std::string gameId;
    int maxSlots = 2;
    bool started = false;
};

// Minimal UPnP IGD port mapper (SSDP discover -> SOAP AddPortMapping).
bool tryUpnpMapPort(uint16_t port) {
    sock_t udp = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp == kInvalidSock) return false;

    int tvMs = 1500;
#ifdef _WIN32
    setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tvMs), sizeof(tvMs));
#else
    timeval tv{1, 500000};
    setsockopt(udp, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &dst.sin_addr);

    const char* msearch =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 1\r\n"
        "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";

    sendto(udp, msearch, static_cast<int>(std::strlen(msearch)), 0,
           reinterpret_cast<sockaddr*>(&dst), sizeof(dst));

    char buf[2048];
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);
    const int n = recvfrom(udp, buf, sizeof(buf) - 1, 0,
                           reinterpret_cast<sockaddr*>(&from), &fromLen);
    closeSock(udp);
    if (n <= 0) return false;
    buf[n] = '\0';

    std::string resp(buf);
    std::string loc;
    size_t p = resp.find("LOCATION:");
    if (p == std::string::npos) p = resp.find("Location:");
    if (p == std::string::npos) p = resp.find("location:");
    if (p != std::string::npos) {
        p += 9;
        while (p < resp.size() && (resp[p] == ' ' || resp[p] == '\t')) ++p;
        size_t e = resp.find_first_of("\r\n", p);
        loc = resp.substr(p, e - p);
    }
    if (loc.rfind("http://", 0) != 0) return false;

    std::string hostPort = loc.substr(7);
    size_t slash = hostPort.find('/');
    if (slash != std::string::npos) hostPort.resize(slash);
    std::string rHost = hostPort;
    uint16_t rPort = 80;
    size_t colon = hostPort.find(':');
    if (colon != std::string::npos) {
        rHost = hostPort.substr(0, colon);
        rPort = static_cast<uint16_t>(std::atoi(hostPort.substr(colon + 1).c_str()));
    }

    // Determine local LAN IP by connecting a UDP socket to the router.
    sock_t probe = socket(AF_INET, SOCK_DGRAM, 0);
    if (probe == kInvalidSock) return false;
    sockaddr_in rAddr{};
    rAddr.sin_family = AF_INET;
    rAddr.sin_port = htons(rPort);
    if (inet_pton(AF_INET, rHost.c_str(), &rAddr.sin_addr) != 1) {
        closeSock(probe);
        return false;
    }
    connect(probe, reinterpret_cast<sockaddr*>(&rAddr), sizeof(rAddr));
    sockaddr_in local{};
    socklen_t localLen = sizeof(local);
    getsockname(probe, reinterpret_cast<sockaddr*>(&local), &localLen);
    closeSock(probe);

    char lanIp[64]{};
    inet_ntop(AF_INET, &local.sin_addr, lanIp, sizeof(lanIp));

    const std::string soapBody =
        "<?xml version=\"1.0\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:AddPortMapping xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\">"
        "<NewRemoteHost></NewRemoteHost>"
        "<NewExternalPort>" + std::to_string(port) + "</NewExternalPort>"
        "<NewProtocol>TCP</NewProtocol>"
        "<NewInternalPort>" + std::to_string(port) + "</NewInternalPort>"
        "<NewInternalClient>" + std::string(lanIp) + "</NewInternalClient>"
        "<NewEnabled>1</NewEnabled>"
        "<NewPortMappingDescription>VitaPortRelay</NewPortMappingDescription>"
        "<NewLeaseDuration>0</NewLeaseDuration>"
        "</u:AddPortMapping></s:Body></s:Envelope>";

    const std::string httpReq =
        "POST /ctl/IPConn HTTP/1.1\r\n"
        "HOST: " + hostPort + "\r\n"
        "CONTENT-TYPE: text/xml; charset=\"utf-8\"\r\n"
        "SOAPACTION: \"urn:schemas-upnp-org:service:WANIPConnection:1#AddPortMapping\"\r\n"
        "CONTENT-LENGTH: " + std::to_string(soapBody.size()) + "\r\n\r\n" + soapBody;

    sock_t tcp = socket(AF_INET, SOCK_STREAM, 0);
    if (tcp == kInvalidSock) return false;
    if (connect(tcp, reinterpret_cast<sockaddr*>(&rAddr), sizeof(rAddr)) != 0) {
        closeSock(tcp);
        return false;
    }
    send(tcp, httpReq.data(), static_cast<int>(httpReq.size()), 0);
    char hbuf[512];
    const int hn = recv(tcp, hbuf, sizeof(hbuf) - 1, 0);
    closeSock(tcp);
    if (hn > 0) {
        hbuf[hn] = '\0';
        return std::strstr(hbuf, "200 OK") != nullptr;
    }
    return false;
}

void sendStr(sock_t fd, const std::string& s) {
    send(fd, s.data(), static_cast<int>(s.size()), 0);
}

}  // namespace

int main(int argc, char** argv) {
    uint16_t port = 7777;
    if (argc >= 2) {
        const int p = std::atoi(argv[1]);
        if (p > 0 && p <= 65535) port = static_cast<uint16_t>(p);
    }

#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::printf("WSAStartup failed\n");
        return 1;
    }
#endif

    std::printf("=== VitaPort Universal Relay Server ===\n");
    std::printf("Port: %u (TCP)\n", static_cast<unsigned>(port));
    if (tryUpnpMapPort(port)) {
        std::printf("UPnP: Port %u forwarded on router!\n", static_cast<unsigned>(port));
    } else {
        std::printf("UPnP: Router did not auto-map port %u (forward manually if hosting over Internet).\n",
                    static_cast<unsigned>(port));
    }

    sock_t listenFd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd == kInvalidSock) {
        std::printf("socket() failed: %d\n", lastNetErr());
        return 1;
    }
    int yes = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    if (bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listenFd, 16) != 0) {
        std::printf("bind/listen failed: %d\n", lastNetErr());
        closeSock(listenFd);
        return 1;
    }

    std::printf("Listening for Vita/Vita3K clients...\n");
    std::vector<Client> clients;
    std::vector<Room> rooms;
    int nextRoomId = 1;

    auto countRoomMembers = [&](int rid) -> int {
        int cnt = 0;
        for (const auto& c : clients) {
            if (c.fd != kInvalidSock && c.roomId == rid) ++cnt;
        }
        return cnt;
    };

    auto dropClient = [&](size_t idx) {
        if (idx >= clients.size()) return;
        const int rid = clients[idx].roomId;
        const bool isHost = (clients[idx].slot == 0);
        closeSock(clients[idx].fd);
        clients[idx].fd = kInvalidSock;
        clients[idx].paired = false;
        clients[idx].roomId = -1;
        clients[idx].slot = -1;

        if (rid >= 0) {
            // If a 2-slot room or host left, close remaining members in that room.
            int remaining = countRoomMembers(rid);
            if (remaining == 0 || isHost) {
                for (auto& c : clients) {
                    if (c.fd != kInvalidSock && c.roomId == rid) {
                        closeSock(c.fd);
                        c.fd = kInvalidSock;
                        c.paired = false;
                        c.roomId = -1;
                        c.slot = -1;
                    }
                }
                rooms.erase(std::remove_if(rooms.begin(), rooms.end(),
                                           [rid](const Room& r) { return r.id == rid; }),
                            rooms.end());
            }
        }
    };

    while (true) {
        clients.erase(std::remove_if(clients.begin(), clients.end(),
                                     [](const Client& c) { return c.fd == kInvalidSock; }),
                      clients.end());

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(listenFd, &rfds);
        sock_t maxFd = listenFd;
        for (const auto& c : clients) {
            FD_SET(c.fd, &rfds);
            if (c.fd > maxFd) maxFd = c.fd;
        }

        if (select(static_cast<int>(maxFd + 1), &rfds, nullptr, nullptr, nullptr) < 0) {
            break;
        }

        if (FD_ISSET(listenFd, &rfds)) {
            sock_t cfd = accept(listenFd, nullptr, nullptr);
            if (cfd != kInvalidSock) {
                Client nc;
                nc.fd = cfd;
                clients.push_back(std::move(nc));
                std::printf("[+] Client connected (total=%u)\n", static_cast<unsigned>(clients.size()));
            }
        }

        char buf[4096];
        for (size_t i = 0; i < clients.size(); ++i) {
            if (clients[i].fd == kInvalidSock || !FD_ISSET(clients[i].fd, &rfds)) continue;
            const int n = recv(clients[i].fd, buf, sizeof(buf), 0);
            if (n <= 0) {
                std::printf("[-] Client disconnected\n");
                dropClient(i);
                continue;
            }

            if (clients[i].paired) {
                const int rid = clients[i].roomId;
                for (size_t j = 0; j < clients.size(); ++j) {
                    if (j != i && clients[j].fd != kInvalidSock && clients[j].roomId == rid) {
                        send(clients[j].fd, buf, n, 0);
                    }
                }
                continue;
            }

            clients[i].ctrlBuf.append(buf, static_cast<size_t>(n));
            size_t nl = clients[i].ctrlBuf.find('\n');
            if (nl != std::string::npos) {
                std::string line = clients[i].ctrlBuf.substr(0, nl);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                clients[i].ctrlBuf.clear();

                if (line.rfind("HOST ", 0) == 0) {
                    std::string rest = line.substr(5);
                    std::string gid = rest;
                    int maxSlots = 2;
                    size_t sp = rest.find(' ');
                    if (sp != std::string::npos) {
                        gid = rest.substr(0, sp);
                        int parsed = std::atoi(rest.substr(sp + 1).c_str());
                        if (parsed >= 2 && parsed <= 16) maxSlots = parsed;
                    }
                    Room r;
                    r.id = nextRoomId++;
                    r.gameId = gid;
                    r.maxSlots = maxSlots;
                    rooms.push_back(r);

                    clients[i].roomId = r.id;
                    clients[i].slot = 0;
                    sendStr(clients[i].fd, "WAIT\n");
                    std::printf("[HOST] Room #%d for '%s' (1/%d slots)\n",
                                r.id, gid.c_str(), maxSlots);
                } else if (line.rfind("JOIN ", 0) == 0) {
                    const std::string gid = line.substr(5);
                    Room* target = nullptr;
                    for (auto& r : rooms) {
                        if (!r.started && r.gameId == gid && countRoomMembers(r.id) < r.maxSlots) {
                            target = &r;
                            break;
                        }
                    }
                    if (!target) {
                        sendStr(clients[i].fd, "NONE\n");
                        std::printf("[JOIN] No open room for '%s'\n", gid.c_str());
                    } else {
                        const int curCount = countRoomMembers(target->id);
                        clients[i].roomId = target->id;
                        clients[i].slot = curCount;
                        const int newCount = curCount + 1;
                        std::printf("[JOIN] Room #%d '%s' (%d/%d slots)\n",
                                    target->id, gid.c_str(), newCount, target->maxSlots);
                        if (newCount >= target->maxSlots) {
                            target->started = true;
                            for (auto& c : clients) {
                                if (c.fd != kInvalidSock && c.roomId == target->id) {
                                    c.paired = true;
                                    sendStr(c.fd, "GO\n");
                                }
                            }
                            std::printf("[ROOM #%d] Full (%d/%d) -> GO!\n",
                                        target->id, newCount, target->maxSlots);
                        } else {
                            sendStr(clients[i].fd, "WAIT\n");
                        }
                    }
                }
            }
        }
    }

    closeSock(listenFd);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
