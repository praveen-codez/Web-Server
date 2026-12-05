#include <stdio.h>
#include <string.h>
#include <winsock2.h>
#include <ws2tcpip.h>


void send_response(SOCKET client_socket, const char * status, const char * content_type, const char * body){
    char response[256];

    int response_len = snprintf(
        response, sizeof(response),
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        status , content_type, strlen(body), body        
    );

    if(response_len < 0 || response_len >= (int)sizeof(response)) {
        printf("Response too large for buffer. \n");
        return;
    }

    int bytes_sent = send(client_socket, response, response_len, 0);
    if(bytes_sent == SOCKET_ERROR){
        printf("send() failed with error: %d\n", WSAGetLastError());
    }    
}

int main(){

    WSADATA wsa;
    int result = WSAStartup(MAKEWORD(2, 2), &wsa);
    if(result != 0){
        printf("WSAStartup failed with error: %d\n", result);
        return 1;
    }
    
    struct sockaddr_in server_addr = {0};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080); //htons converts Little-Endian to Big-Endian
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY); // When we want our program to lisen and all of the network connections like wifi and ethernet

    SOCKET server_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if(server_socket == INVALID_SOCKET){
        printf("Invalid socket, err: %d\n",WSAGetLastError());
        WSACleanup();
        return 1;
    }

    if(bind(server_socket, (struct sockaddr *)&server_addr, sizeof(server_addr)) == SOCKET_ERROR){
        printf("err: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }
    if(listen(server_socket, SOMAXCONN) == SOCKET_ERROR){
        printf("err: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }

    printf("Socket created and binded to port 8080\n");
    printf("Server listening on port 8080\n");





    while(1){

        struct sockaddr_in client_addr  = {0};
        int client_len = sizeof(client_addr);\

        SOCKET client_socket = accept(server_socket, (struct sockaddr *)&client_addr, &client_len);
        if(client_socket == INVALID_SOCKET){
            printf("err: %d\n", WSAGetLastError());
            closesocket(server_socket);
            WSACleanup();
            return 1;
        }

        printf("Client connected from port %u !\n", ntohs(client_addr.sin_port));

        char buffer[4096];
        int bytes_received = recv(client_socket, buffer, (int)(sizeof(buffer)-1), 0);

        if(bytes_received > 0){
            buffer[bytes_received] = '\0';

            char method[16];
            char path[256];
            char version[16];

            int parsed = sscanf(buffer, "%15s %255s %15s", method, path , version);

            if(parsed < 3){
                printf("Malformed request recieved.\n");
                send_response(client_socket, "400 Bad Request", "text/plain", "400 Bad Request");
            }
            else{
                printf("[Port %u] %s %s (%s)\n", ntohs(client_addr.sin_port), method, path, version);

                if (strcmp(method, "GET") != 0) {
                    send_response(client_socket, "405 Method Not Allowed", "text/plain", "405 Method Not Allowed");
                } else if (strcmp(path, "/") == 0) {
                    const char *home_html =
                        "<!DOCTYPE html>"
                        "<html><body>"
                        "<h1>Home Page</h1>"
                        "<p>Served directly from raw C sockets.</p>"
                        "<a href=\"/about\">Go to About</a>"
                        "</body></html>";
                    send_response(client_socket, "200 OK", "text/html", home_html);
                } else if (strcmp(path, "/about") == 0) {
                    const char *about_html =
                        "<!DOCTYPE html>"
                        "<html><body>"
                        "<h1>About</h1>"
                        "<p>Built from scratch on Windows using Winsock2.</p>"
                        "<a href=\"/\">Back Home</a>"
                        "</body></html>";
                    send_response(client_socket, "200 OK", "text/html", about_html);
                } else {
                    const char *not_found_html =
                        "<!DOCTYPE html>"
                        "<html><body>"
                        "<h1>404 - Page Not Found</h1>"
                        "<a href=\"/\">Back Home</a>"
                        "</body></html>";
                    send_response(client_socket, "404 Not Found", "text/html", not_found_html);
                }
            }
        } else if (bytes_received == 0) {
            printf("Client disconnected before sending data.\n");
        } else {
            printf("recv() failed with error: %d\n", WSAGetLastError());
        }

        closesocket(client_socket);

    }

    closesocket(server_socket);
    WSACleanup();
    return 0;
}

