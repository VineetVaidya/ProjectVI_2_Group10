/*
 * client.cpp - Aircraft Telemetry Client
 *
 * Reads a telemetry file line by line, packetizes the data
 * with an aircraft ID, and transmits it to the server over TCP.
 */

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")

#include <string>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>


static const char* DEFAULT_IP = "10.0.0.15";
static const int   DEFAULT_PORT = 27015;


//  Network Communication 

void initWinsock() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed: %d\n", WSAGetLastError());
        exit(1);
    }
}

SOCKET connectToServer(const std::string& serverIP, int port) {
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup();
        exit(1);
    }

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);

    if (inet_pton(AF_INET, serverIP.c_str(), &addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid server IP: %s\n", serverIP.c_str());
        closesocket(sock);
        WSACleanup();
        exit(1);
    }

    if (connect(sock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "Cannot connect to %s:%d (error %d)\n",
            serverIP.c_str(), port, WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        exit(1);
    }

    return sock;
}

void sendPacket(SOCKET sock, const std::string& packet) {
    int total = 0;
    int len = (int)packet.size();
    const char* data = packet.c_str();
    while (total < len) {
        int sent = send(sock, data + total, len - total, 0);
        if (sent == SOCKET_ERROR) {
            fprintf(stderr, "send() failed: %d\n", WSAGetLastError());
            closesocket(sock);
            WSACleanup();
            exit(1);
        }
        total += sent;
    }
}

void cleanup(SOCKET sock) {
    closesocket(sock);
    WSACleanup();
}




// Scans current directory for a telemetry file when none is provided.

std::string findTelemetryFile() {
    const char* candidates[] = {
        "telemetry.txt",
        "katl-kefd-B737-700.txt",
        NULL
    };
    for (int i = 0; candidates[i]; i++) {
        std::ifstream f(candidates[i]);
        if (f.good()) return candidates[i];
    }

    WIN32_FIND_DATAA fd;
    const char* patterns[] = { "Telem*.txt", "katl*.txt", NULL };
    for (int i = 0; patterns[i]; i++) {
        HANDLE h = FindFirstFileA(patterns[i], &fd);
        if (h != INVALID_HANDLE_VALUE) {
            std::string name = fd.cFileName;
            FindClose(h);
            return name;
        }
    }
    return "";
}


bool readNextReading(std::ifstream& file, double& timestamp, double& fuel) {
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty()) continue;

       
        const char* start = line.c_str();
        const char* prefix = strstr(start, "QUANTITY,");
        if (prefix) start = prefix + 9;

    
        int dd, mm, yyyy, h, m, s;
        double f;
        if (sscanf_s(start, " %d_%d_%d %d:%d:%d,%lf",
            &dd, &mm, &yyyy, &h, &m, &s, &f) == 7) {
            timestamp = h * 3600.0 + m * 60.0 + s;
            fuel = f;
            return true;
        }
    }
    return false;
}


//  Packetizer 

std::string buildTelemetryPacket(const std::string& aircraftID,
    double timestamp, double fuel) {
    char buf[256];
    sprintf_s(buf, sizeof(buf), "%s,%.1f,%.4f\n",
        aircraftID.c_str(), timestamp, fuel);
    return std::string(buf);
}

std::string buildEndPacket(const std::string& aircraftID) {
    return aircraftID + ",END\n";
}



int main(int argc, char* argv[]) {
    std::string serverIP = (argc > 1) ? argv[1] : DEFAULT_IP;
    int         port = (argc > 2) ? atoi(argv[2]) : DEFAULT_PORT;
    std::string filePath = (argc > 3) ? argv[3] : "";

    
    char idBuf[32];
    sprintf_s(idBuf, sizeof(idBuf), "AC-%lu", GetCurrentProcessId());
    std::string aircraftID = idBuf;

    // detect telemetry file if not specified
    if (filePath.empty()) {
        filePath = findTelemetryFile();
        if (filePath.empty()) {
            fprintf(stderr, "No telemetry file found in current directory.\n");
            fprintf(stderr, "Usage: Client.exe [serverIP] [port] [telemetryFile]\n");
            return 1;
        }
    }

    printf("[%s] Starting flight -> %s:%d using %s\n",
        aircraftID.c_str(), serverIP.c_str(), port, filePath.c_str());

    initWinsock();
    SOCKET sock = connectToServer(serverIP, port);
    printf("[%s] Connected.\n", aircraftID.c_str());

    std::ifstream file(filePath);
    if (!file.is_open()) {
        fprintf(stderr, "Cannot open telemetry file: %s\n", filePath.c_str());
        WSACleanup();
        return 1;
    }

    double timestamp, fuel;
    int count = 0;

    while (readNextReading(file, timestamp, fuel)) {
        std::string packet = buildTelemetryPacket(aircraftID, timestamp, fuel);
        sendPacket(sock, packet);
        count++;

        if (count % 50 == 0) {
            printf("[%s] Sent %d readings (fuel=%.2f)\n",
                aircraftID.c_str(), count, fuel);
        }

        Sleep(100);  
    }

    sendPacket(sock, buildEndPacket(aircraftID));
    printf("[%s] Flight complete. Sent %d readings.\n",
        aircraftID.c_str(), count);

    file.close();
    cleanup(sock);
    return 0;
}
