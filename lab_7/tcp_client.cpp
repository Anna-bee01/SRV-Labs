#include <iostream>
#include <WS2tcpip.h>
#include <string>
#pragma comment(lib, "ws2_32.lib")
using namespace std;

int main() {
    setlocale(LC_ALL, "Russian");
    string ipAddress = "127.0.0.1";
    int port = 54000;

    WSAData data;
    WORD ver = MAKEWORD(2, 2);
    if (WSAStartup(ver, &data) != 0) {
        cerr << "Can't start Winsock!" << endl;
        return 1;
    }

    SOCKET sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == INVALID_SOCKET) {
        cerr << "Can't create socket!" << endl;
        WSACleanup();
        return 1;
    }

    sockaddr_in hint;
    hint.sin_family = AF_INET;
    hint.sin_port = htons(port);
    inet_pton(AF_INET, ipAddress.c_str(), &hint.sin_addr);

    if (connect(sock, (sockaddr*)&hint, sizeof(hint)) == SOCKET_ERROR) {
        cerr << "Can't connect to server!" << endl;
        closesocket(sock);
        WSACleanup();
        return 1;
    }

    char buf[4096];
    string userInput;

    cout << "TCP Клиент подключен. Введите сообщение (для выхода введите 'exit'):" << endl;
    do {
        cout << "> ";
        getline(cin, userInput);

        if (userInput.size() > 0) {
            int sendResult = send(sock, userInput.c_str(), userInput.size(), 0);
            if (sendResult != SOCKET_ERROR) {
                ZeroMemory(buf, 4096);
                int bytesReceived = recv(sock, buf, 4096, 0);
                if (bytesReceived > 0) {
                    cout << "СЕРВЕР: " << string(buf, 0, bytesReceived) << endl;
                }
            }
        }
    } while (userInput != "exit"); // Условие выхода

    closesocket(sock);
    WSACleanup();
    return 0;
}