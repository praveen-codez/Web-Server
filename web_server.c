#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


int send_all(SOCKET sock, const char * data, int len){
    int total_sent = 0;

    while(total_sent < len){
        int bytes_sent = send(sock, data+total_sent, len-total_sent, 0);
        if (bytes_sent == SOCKET_ERROR || bytes_sent == 0) {
            printf("send() failed with error: %d\n", WSAGetLastError());
            return -1;
        }
        total_sent += bytes_sent;
    }

    return 0;
}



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

    int bytes_sent = send_all(client_socket, response, response_len);
    if(bytes_sent == SOCKET_ERROR){
        printf("send() failed with error: %d\n", WSAGetLastError());
    }    
}


const char *get_mime_type(const char * filepath){
    const char *ext = strrchr(filepath, '.');
    if(ext == NULL) return "application/octet-stream";

    if (strcmp(ext, ".html") == 0 || strcmp(ext, ".htm") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0)  return "text/css";
    if (strcmp(ext, ".js") == 0)   return "application/javascript";
    if (strcmp(ext, ".png") == 0)  return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".ico") == 0)  return "image/x-icon";
    if (strcmp(ext, ".txt") == 0)  return "text/plain";


    return "application/octet-stream";
}

void serve_file(SOCKET client_socket, const char * path){
    if (strstr(path, "..") != NULL || strchr(path, '\\') != NULL) {
        send_response(client_socket, "403 Forbidden", "text/plain", "403 Forbidden");
        return;
    }


    char filepath[512];
    int path_len;

    if(strcmp(path , "/") == 0){
        path_len = snprintf(filepath, sizeof(filepath), "public/index.html");
    } else{
        path_len = snprintf(filepath, sizeof(filepath), "public/%s", path);
    }

    if(path_len < 0 || path_len >= (int)sizeof(filepath)){
        send_response(client_socket, "414 URI Too Long", "text/plain", "414 URI Too Long");
        return;
    }


    FILE *fp = fopen(filepath, "rb");
    if(fp == NULL){
        send_response(client_socket, "404 Not Found", "text/html", "<h1>404 - File Not Found</h1><a href=\"/\">Back Home</a>");
        return;
    }

    if(fseek(fp, 0, SEEK_END) != 0){
        fclose(fp);
        send_response(client_socket, "500 Internal Server Error", "text/plain", "500 Internal Server Error");
        return;
    }

    long file_size = ftell(fp);
    if(file_size < 0){
        fclose(fp);
        send_response(client_socket, "500 Internal Server Error", "text/plain", "500 Internal Server Error");
        return;
    }
    rewind(fp);


    char * file_data = NULL;
    if(file_size > 0){
        file_data = malloc((size_t)file_size);
        if(file_data == NULL){
            fclose(fp);
            send_response(client_socket, "500 Internal Server Error", "text/plain", "Out of memory");
            return;
        }

        size_t bytes_read = fread(file_data, 1, (size_t)file_size, fp);
        if(bytes_read != (size_t)file_size){
            free(file_data);
            fclose(fp);
            send_response(client_socket, "500 Internal Server Error", "text/plain", "Failed to read file");
            return;
        }
    }
    fclose(fp);

    char header[1024];
    int header_len = snprintf(
        header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n"
        "\r\n",

        get_mime_type(filepath),
        file_size
    );


    if(header_len < 0 || header_len >= (int)sizeof(header)){
        free(file_data);
        return;
    }

    if(send_all(client_socket, header, header_len) == SOCKET_ERROR){
        printf("send() header failed with error: %d\n", WSAGetLastError());
        free(file_data);
        return;
    }

    if (file_size > 0) {
        if (send_all(client_socket, file_data, (int)file_size) == SOCKET_ERROR) {
            printf("send() body failed with error: %d\n", WSAGetLastError());
        }
    }

    free(file_data);
}


unsigned __stdcall handle_client(void *args){
    SOCKET client_socket = *(SOCKET *)args;
    free(args);

    char buffer[4096];
    int bytes_received = recv(client_socket, buffer, (int)(sizeof(buffer) - 1), 0);

    if (bytes_received > 0) {
        buffer[bytes_received] = '\0';

        char method[16];
        char path[256];
        char version[16];

        int parsed = sscanf(buffer, "%15s %255s %15s", method, path, version);

        if (parsed != 3) {
            printf("[Thread %lu] Malformed request received.\n", GetCurrentThreadId());
            send_response(client_socket, "400 Bad Request", "text/plain", "400 Bad Request");
        } else {
            printf("[Thread %lu] %s %s (%s)\n", GetCurrentThreadId(), method, path, version);

            if (strcmp(method, "GET") != 0) {
                send_response(client_socket, "405 Method Not Allowed", "text/plain", "405 Method Not Allowed");
            } else {
                serve_file(client_socket, path);
            }
        }
    } else if (bytes_received == 0) {
        printf("[Thread %lu] Client disconnected before sending data.\n", GetCurrentThreadId());
    } else {
        printf("[Thread %lu] recv() failed with error: %d\n", GetCurrentThreadId(), WSAGetLastError());
    }

    // 3. This worker owns client_socket, so this worker closes it
    closesocket(client_socket);
    return 0;
}


int main(){
    WSADATA wsa;
    int result = WSAStartup(MAKEWORD(2, 2), &wsa);
    if(result != 0){
        printf("WSAStartup failed with error: %d\n", result);
        return 1;
    }

    SOCKET server_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server_socket == INVALID_SOCKET) {
        printf("socket() failed with error: %d\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }


    int opt = 1;

    if(setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR,(const char *)&opt, sizeof(opt) == SOCKET_ERROR)){
         printf("setsockopt(SO_REUSEADDR) warning: %d\n", WSAGetLastError());
    }

    struct sockaddr_in server_addr = {0};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080);
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);



    if(bind(server_socket, (const struct sockaddr *)&server_addr, sizeof(server_addr)) == SOCKET_ERROR){
        printf("bind() failed with error: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }

    if (listen(server_socket, SOMAXCONN) == SOCKET_ERROR) {
        printf("listen() failed with error: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }

    printf("Multi-threaded server listening on http://localhost:8080 (Press Ctrl+C to stop)...\n");


    while(1){
        struct sockaddr_in client_addr = {0};
        int client_len = sizeof(client_addr);

        SOCKET client_socket = accept(server_socket, (struct sockaddr *)&client_addr, &client_len);
        if (client_socket == INVALID_SOCKET) {
            printf("accept() failed with error: %d\n", WSAGetLastError());
            continue;
        }

        SOCKET * client_ptr = malloc(sizeof(client_socket));
        if(client_ptr == NULL){
            printf("malloc() failed.\n");
            closesocket(client_socket);
            continue;
        }

        *client_ptr = client_socket;

        uintptr_t thread = _beginthreadex(NULL, 0, handle_client, client_ptr, 0, NULL);
        if (thread == 0) {
            printf("_beginthreadex() failed.\n");
            free(client_ptr);
            closesocket(client_socket);
            continue;
        }

        CloseHandle((HANDLE)thread);
    }

    closesocket(server_socket);
    WSACleanup();
    return 0;
}