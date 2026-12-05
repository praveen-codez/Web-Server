#include <stdio.h>
#include <winsock2.h>
#include <ws2tcpip.h>


int main(){    
    WSADATA wsa;
    int result = WSAStartup(MAKEWORD(2, 2), &wsa);
    if(result != 0){
        printf("WSAStartup failed with error: %d\n", result);
        return 1;
    }
    
    struct sockaddr_in server_addr = {0};

    server_addr.sin_family = AF_INET;

    // 8080 -> 0x1F90 -> sotred in modern machines as -> low_addr: 0x90, high_addr: 0x1F (little-endian)
    // network stack reads the low_addr first then high_addr and interprets as 0x901F instead of 0x1F90 (big-endian)
    server_addr.sin_port = htons(8080); //htons converts Little-Endian to Big-Endian

    // inet_pton(AF_INET, "127.0.0.1", &server_addr.sin_addr);  <---- when we want our program to only listen on local host
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY); // When we want our program to lisen and all of the network connections like wifi and ethernet

    SOCKET server_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if(server_socket == INVALID_SOCKET){
        printf("Invalid socket, err: %d\n",WSAGetLastError());
        WSACleanup();
        return 1;
    }

    int bind_var = bind(server_socket, (struct sockaddr *)&server_addr, sizeof(server_addr));

    if(bind_var == SOCKET_ERROR){
        printf("err: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }

    printf("Socket created and binded to port 8080");


    closesocket(server_socket);
    WSACleanup();
    return 0;
}

