/*
 * server.cpp - Aircraft Fleet Fuel Consumption Server
 *
 * Listens for TCP client connections, receives telemetry packets,
 * calculates running average fuel consumption per aircraft,
 * and serves fleet data via HTTP for the dashboard.

 */

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")

#include <string>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>



struct ClientData {
    std::string aircraftID;
    double initialTime;
    double initialFuel;
    double latestTime;
    double latestFuel;
    double avgConsumption;  
    bool   flightEnded;
    bool   initialized;     
};

 
std::map<std::string, ClientData> g_fleetData;
CRITICAL_SECTION g_fleetLock;

// Counters for dashboard
volatile long g_activeClients = 0;
volatile long g_totalPackets = 0;

//  Connection Manager (SDD Module)
// ============================================================

void initWinsock() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed: %d\n", WSAGetLastError());
        exit(1);
    }
}

SOCKET createListeningSocket(int port) {
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        exit(1);
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons((u_short)port);

    if (bind(sock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "bind() failed on port %d: %d\n", port, WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        exit(1);
    }

    if (listen(sock, SOMAXCONN) == SOCKET_ERROR) {
        fprintf(stderr, "listen() failed: %d\n", WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        exit(1);
    }

    return sock;
}

//  Fuel Consumption Processing Engine 
// ============================================================

void updateFuelConsumption(const std::string& id, double timestamp, double fuel) {
    EnterCriticalSection(&g_fleetLock);

    ClientData& cd = g_fleetData[id];

    if (!cd.initialized) {
        cd.aircraftID = id;
        cd.initialTime = timestamp;
        cd.initialFuel = fuel;
        cd.latestTime = timestamp;
        cd.latestFuel = fuel;
        cd.avgConsumption = 0.0;
        cd.flightEnded = false;
        cd.initialized = true;
    }
    else {
        cd.latestTime = timestamp;
        cd.latestFuel = fuel;
        double dt = cd.latestTime - cd.initialTime;
        if (dt > 0.0) {
            cd.avgConsumption = (cd.initialFuel - cd.latestFuel) / dt;
        }
    }

    LeaveCriticalSection(&g_fleetLock);
}


//  Flight Lifecycle Manager 


void endFlight(const std::string& id) {
    EnterCriticalSection(&g_fleetLock);

    if (g_fleetData.count(id)) {
        g_fleetData[id].flightEnded = true;
    }

    LeaveCriticalSection(&g_fleetLock);
}


//  Client Handler / Worker Thread 

// Reads from socket into buffer
// Returns false on disconnect.
bool receiveLine(SOCKET sock, std::string& buffer, std::string& line) {
    while (true) {
        size_t pos = buffer.find('\n');
        if (pos != std::string::npos) {
            line = buffer.substr(0, pos);
            
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            buffer.erase(0, pos + 1);
            return true;
        }

        char tmp[1024];
        int bytes = recv(sock, tmp, sizeof(tmp), 0);
        if (bytes <= 0) {
            return false;
        }
        buffer.append(tmp, bytes);
    }
}

// Parses "aircraftID,timestamp,fuel" into components.
// Returns false if this is an END packet 
bool parseTelemetryPacket(const std::string& line,
    std::string& id, double& timestamp, double& fuel) {
   
    size_t c1 = line.find(',');
    if (c1 == std::string::npos) return false;

    id = line.substr(0, c1);
    std::string rest = line.substr(c1 + 1);

    if (rest == "END") {
        return false;
    }

   
    size_t c2 = rest.find(',');
    if (c2 == std::string::npos) return false;

    timestamp = atof(rest.substr(0, c2).c_str());
    fuel = atof(rest.substr(c2 + 1).c_str());
    return true;
}

DWORD WINAPI clientHandler(LPVOID param) {
    SOCKET clientSock = (SOCKET)(uintptr_t)param;
    std::string buffer;
    std::string line;
    std::string lastID;

    InterlockedIncrement(&g_activeClients);
    printf("[Server] Client connected. (%ld active)\n", g_activeClients);

    while (receiveLine(clientSock, buffer, line)) {
        InterlockedIncrement(&g_totalPackets);
        std::string id;
        double timestamp, fuel;

        if (parseTelemetryPacket(line, id, timestamp, fuel)) {
            lastID = id;
            updateFuelConsumption(id, timestamp, fuel);
            printf("[%s] t=%.1fs  fuel=%.1fgal  rate=%.4fgal/s\n",
                id.c_str(), timestamp, fuel,
                g_fleetData[id].avgConsumption);
        }
        else {
    
            size_t c = line.find(',');
            if (c != std::string::npos) {
                id = line.substr(0, c);
                std::string cmd = line.substr(c + 1);
                if (cmd == "END") {
                    endFlight(id);
                    EnterCriticalSection(&g_fleetLock);
                    double finalRate = g_fleetData[id].avgConsumption;
                    LeaveCriticalSection(&g_fleetLock);
                    printf("[%s] FLIGHT ENDED  avg=%.4fgal/s\n", id.c_str(), finalRate);
                }
                else {
                    fprintf(stderr, "[Warning] Bad packet: %s\n", line.c_str());
                }
            }
        }
    }

    // Client disconnected without END packet
    if (!lastID.empty()) {
        EnterCriticalSection(&g_fleetLock);
        bool ended = g_fleetData.count(lastID) && g_fleetData[lastID].flightEnded;
        LeaveCriticalSection(&g_fleetLock);
        if (!ended) {
            endFlight(lastID);
            printf("[%s] Client disconnected, flight finalized.\n", lastID.c_str());
        }
    }

    InterlockedDecrement(&g_activeClients);
    printf("[Server] Client disconnected. (%ld active)\n", g_activeClients);
    closesocket(clientSock);
    return 0;
}

//  HTTP Server for Dashboard 
// ============================================================

std::string buildFleetJSON() {
    EnterCriticalSection(&g_fleetLock);

    std::string json = "{\"fleet\":[";
    bool first = true;

    for (auto& pair : g_fleetData) {
        const ClientData& cd = pair.second;
        if (!first) json += ",";
        first = false;

        char entry[512];
        sprintf_s(entry, sizeof(entry),
            "{\"id\":\"%s\",\"fuelRate\":%.4f,\"initialFuel\":%.1f,"
            "\"currentFuel\":%.1f,\"elapsed\":%.1f,\"status\":\"%s\"}",
            cd.aircraftID.c_str(),
            cd.avgConsumption,
            cd.initialFuel,
            cd.latestFuel,
            cd.latestTime - cd.initialTime,
            cd.flightEnded ? "ended" : "active");
        json += entry;
    }

    json += "],";

    char meta[128];
    sprintf_s(meta, sizeof(meta),
        "\"clients\":%ld,\"packets\":%ld",
        g_activeClients, g_totalPackets);
    json += meta;
    json += "}";

    LeaveCriticalSection(&g_fleetLock);
    return json;
}

void handleHTTPClient(SOCKET sock) {
    
    char req[2048];
    recv(sock, req, sizeof(req), 0);

    std::string body = buildFleetJSON();

    char header[512];
    sprintf_s(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n"
        "\r\n",
        (int)body.size());

    std::string response = std::string(header) + body;
    send(sock, response.c_str(), (int)response.size(), 0);
    closesocket(sock);
}

DWORD WINAPI httpServer(LPVOID param) {
    int port = (int)(uintptr_t)param;

    SOCKET listenSock = createListeningSocket(port);
    printf("[HTTP] Dashboard endpoint running on port %d\n", port);

    while (true) {
        SOCKET client = accept(listenSock, NULL, NULL);
        if (client != INVALID_SOCKET) {
            handleHTTPClient(client);
        }
    }
    return 0;
}




int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Usage: server.exe <port>\n");
        printf("  HTTP dashboard will run on <port + 1>\n");
        return 1;
    }

    int port = atoi(argv[1]);

    initWinsock();
    InitializeCriticalSection(&g_fleetLock);

    // Start HTTP server thread on port + 1
    int httpPort = port + 1;
    CreateThread(NULL, 0, httpServer, (LPVOID)(uintptr_t)httpPort, 0, NULL);

    //telemetry listener
    SOCKET listenSock = createListeningSocket(port);
    printf("[Server] Listening for aircraft on port %d\n", port);
    printf("[Server] Ready. Waiting for connections...\n");

    while (true) {
        SOCKET clientSock = accept(listenSock, NULL, NULL);
        if (clientSock == INVALID_SOCKET) {
            fprintf(stderr, "accept() failed: %d\n", WSAGetLastError());
            continue;
        }

        // Spawn a worker thread for this client
        CreateThread(NULL, 0, clientHandler,
            (LPVOID)(uintptr_t)clientSock, 0, NULL);
    }

    closesocket(listenSock);
    DeleteCriticalSection(&g_fleetLock);
    WSACleanup();
    return 0;
}