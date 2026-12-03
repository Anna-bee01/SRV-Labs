#include <iostream>
#include <WS2tcpip.h>
#include <string>
#pragma comment (lib, "ws2_32.lib")
using namespace std;

int main() {
    setlocale(LC_ALL, "Russian");
    WSADATA wsData;
    WORD ver = MAKEWORD(2, 2);
    if (WSAStartup(ver, &wsData) != 0) {
        cerr << "Can't Initialize winsock!" << endl;
        return 1;
    }

    SOCKET listening = socket(AF_INET, SOCK_STREAM, 0);
    if (listening == INVALID_SOCKET) {
        cerr << "Can't create a socket!" << endl;
        return 1;
    }

    sockaddr_in hint;
    hint.sin_family = AF_INET;
    hint.sin_port = htons(54000);
    hint.sin_addr.S_un.S_addr = INADDR_ANY;
    bind(listening, (sockaddr*)&hint, sizeof(hint));
    listen(listening, SOMAXCONN);

    sockaddr_in client;
    int clientSize = sizeof(client);

    cout << "TCP Сервер ждет подключения..." << endl;
    SOCKET clientSocket = accept(listening, (sockaddr*)&client, &clientSize);
    if (clientSocket == INVALID_SOCKET) {
        cerr << "Problem with client connecting!" << endl;
        return 1;
    }

    cout << "Клиент подключен." << endl;
    char buf[4096];

    while (true) {
        ZeroMemory(buf, 4096);
        int bytesReceived = recv(clientSocket, buf, 4096, 0);

        if (bytesReceived == SOCKET_ERROR) {
            cerr << "Error in recv(). Quitting" << endl;
            break;
        }
        if (bytesReceived == 0) {
            cout << "Client disconnected " << endl;
            break;
        }

        string receivedMsg(buf, bytesReceived);
        cout << "Получено: " << receivedMsg << endl;

        // Условие выхода: если клиент прислал "exit"
        if (receivedMsg == "exit") {
            cout << "Получен спецсимвол. Сервер завершает работу." << endl;
            break;
        }

        // Отправляем эхо-ответ
        send(clientSocket, buf, bytesReceived, 0);
    }

    closesocket(clientSocket);
    closesocket(listening);
    WSACleanup();
    return 0;
}