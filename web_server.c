#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    SOCKET socket;
    struct sockaddr_in addr;
} ClientContext;

int send_all(SOCKET sock, const char *data, int len) {
    int total_sent = 0;

    while (total_sent < len) {
        int bytes_sent = send(sock, data + total_sent, len - total_sent, 0);
        if (bytes_sent == SOCKET_ERROR || bytes_sent == 0) {
            printf("[Thread %5lu] send() failed with error: %d\n", GetCurrentThreadId(), WSAGetLastError());
            return -1;
        }
        total_sent += bytes_sent;
    }

    return 0;
}

void send_response(SOCKET client_socket, const char *status, const char *content_type, const char *body) {
    char response[4096];

    int response_len = snprintf(
        response, sizeof(response),
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        status, content_type, strlen(body), body
    );

    if (response_len < 0 || response_len >= (int)sizeof(response)) {
        printf("[Thread %5lu] Response too large for buffer.\n", GetCurrentThreadId());
        return;
    }

    send_all(client_socket, response, response_len);
}

const char *get_mime_type(const char *filepath) {
    const char *ext = strrchr(filepath, '.');
    if (ext == NULL) return "application/octet-stream";

    if (strcmp(ext, ".html") == 0 || strcmp(ext, ".htm") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0)  return "text/css";
    if (strcmp(ext, ".js") == 0)   return "application/javascript";
    if (strcmp(ext, ".png") == 0)  return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".ico") == 0)  return "image/x-icon";
    if (strcmp(ext, ".txt") == 0)  return "text/plain";
    if (strcmp(ext, ".gif") == 0) return "image/gif";

    return "application/octet-stream";
}

void serve_file(SOCKET client_socket, const char *path, const char *client_info) {
    unsigned long tid = GetCurrentThreadId();

    // 1. Block directory traversal
    if (strstr(path, "..") != NULL || strchr(path, '\\') != NULL) {
        printf("[Thread %5lu] [%s] -> 403 Forbidden (blocked path traversal: %s)\n", tid, client_info, path);
        send_response(client_socket, "403 Forbidden", "text/plain", "403 Forbidden");
        return;
    }

    // 2. Map URL path to public/
    char filepath[512];
    int path_len;

    if (strcmp(path, "/") == 0) {
        path_len = snprintf(filepath, sizeof(filepath), "public/index.html");
    } else {
        path_len = snprintf(filepath, sizeof(filepath), "public%s", path);
    }

    if (path_len < 0 || path_len >= (int)sizeof(filepath)) {
        printf("[Thread %5lu] [%s] -> 414 URI Too Long\n", tid, client_info);
        send_response(client_socket, "414 URI Too Long", "text/plain", "414 URI Too Long");
        return;
    }

    // 3. Open in binary mode
    FILE *fp = fopen(filepath, "rb");
    if (fp == NULL) {
        printf("[Thread %5lu] [%s] -> 404 Not Found (%s)\n", tid, client_info, filepath);
        send_response(client_socket, "404 Not Found", "text/html",
                      "<h1>404 - File Not Found</h1><a href=\"/\">Back Home</a>");
        return;
    }

    // 4. Measure file size
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        printf("[Thread %5lu] [%s] -> 500 Internal Server Error (fseek failed)\n", tid, client_info);
        send_response(client_socket, "500 Internal Server Error", "text/plain", "500 Internal Server Error");
        return;
    }

    long file_size = ftell(fp);
    if (file_size < 0) {
        fclose(fp);
        printf("[Thread %5lu] [%s] -> 500 Internal Server Error (ftell failed)\n", tid, client_info);
        send_response(client_socket, "500 Internal Server Error", "text/plain", "500 Internal Server Error");
        return;
    }
    rewind(fp);

    // 5. Read raw bytes into heap
    char *file_data = NULL;
    if (file_size > 0) {
        file_data = malloc((size_t)file_size);
        if (file_data == NULL) {
            fclose(fp);
            printf("[Thread %5lu] [%s] -> 500 Internal Server Error (out of memory)\n", tid, client_info);
            send_response(client_socket, "500 Internal Server Error", "text/plain", "Out of memory");
            return;
        }

        size_t bytes_read = fread(file_data, 1, (size_t)file_size, fp);
        if (bytes_read != (size_t)file_size) {
            free(file_data);
            fclose(fp);
            printf("[Thread %5lu] [%s] -> 500 Internal Server Error (fread failed)\n", tid, client_info);
            send_response(client_socket, "500 Internal Server Error", "text/plain", "Failed to read file");
            return;
        }
    }
    fclose(fp);

    // 6. Send headers
    const char *mime_type = get_mime_type(filepath);
    char header[1024];
    int header_len = snprintf(
        header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n"
        "\r\n",
        mime_type,
        file_size
    );

    if (header_len < 0 || header_len >= (int)sizeof(header)) {
        free(file_data);
        return;
    }

    if (send_all(client_socket, header, header_len) != 0) {
        free(file_data);
        return;
    }

    // 7. Send raw binary body
    if (file_size > 0) {
        if (send_all(client_socket, file_data, (int)file_size) != 0) {
            free(file_data);
            return;
        }
    }

    printf("[Thread %5lu] [%s] -> 200 OK | %s | %s | %ld bytes\n",
           tid, client_info, filepath, mime_type, file_size);

    free(file_data);
}

unsigned __stdcall handle_client(void *args) {
    ClientContext *ctx = (ClientContext *)args;
    SOCKET client_socket = ctx->socket;
    struct sockaddr_in client_addr = ctx->addr;
    free(ctx);

    unsigned long tid = GetCurrentThreadId();
    char client_ip[INET_ADDRSTRLEN] = "unknown";
    inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));

    char client_info[64];
    snprintf(client_info, sizeof(client_info), "%s:%u", client_ip, ntohs(client_addr.sin_port));

    char buffer[4096];
    int bytes_received = recv(client_socket, buffer, (int)(sizeof(buffer) - 1), 0);

    if (bytes_received > 0) {
        buffer[bytes_received] = '\0';

        char method[16];
        char path[256];
        char version[16];

        int parsed = sscanf(buffer, "%15s %255s %15s", method, path, version);

        if (parsed != 3) {
            printf("[Thread %5lu] [%s] -> 400 Bad Request (malformed request)\n", tid, client_info);
            send_response(client_socket, "400 Bad Request", "text/plain", "400 Bad Request");
        } else {
            printf("[Thread %5lu] [%s] %s %s %s\n", tid, client_info, method, path, version);

            if (strcmp(method, "GET") != 0) {
                printf("[Thread %5lu] [%s] -> 405 Method Not Allowed (%s)\n", tid, client_info, method);
                send_response(client_socket, "405 Method Not Allowed", "text/plain", "405 Method Not Allowed");
            } else {
                serve_file(client_socket, path, client_info);
            }
        }
    } else if (bytes_received == 0) {
        printf("[Thread %5lu] [%s] Client disconnected before sending data.\n", tid, client_info);
    } else {
        printf("[Thread %5lu] [%s] recv() failed with error: %d\n", tid, client_info, WSAGetLastError());
    }

    closesocket(client_socket);
    printf("[Thread %5lu] [%s] Connection closed.\n", tid, client_info);
    return 0;
}

int main(void) {
    printf("================================================================\n");
    printf("  C HTTP/1.1 Multi-Threaded Web Server (Winsock2)\n");
    printf("================================================================\n");

    WSADATA wsa;
    int result = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (result != 0) {
        printf("[ERROR]  WSAStartup failed with error: %d\n", result);
        return 1;
    }
    printf("[INIT]   Winsock 2.2 initialized\n");

    SOCKET server_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server_socket == INVALID_SOCKET) {
        printf("[ERROR]  socket() failed with error: %d\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }
    printf("[SOCKET] Listening TCP socket created (AF_INET, SOCK_STREAM)\n");

    int opt = 1;
    if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt)) == SOCKET_ERROR) {
        printf("[WARN]   setsockopt(SO_REUSEADDR) failed: %d\n", WSAGetLastError());
    } else {
        printf("[OPT]    SO_REUSEADDR enabled (TIME_WAIT reuse)\n");
    }

    struct sockaddr_in server_addr = {0};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080);
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server_socket, (const struct sockaddr *)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
        printf("[ERROR]  bind() failed with error: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }
    printf("[BIND]   Bound to 0.0.0.0:8080 (host: 0x%04X -> htons: 0x%04X)\n",
           8080, (unsigned int)server_addr.sin_port);

    if (listen(server_socket, SOMAXCONN) == SOCKET_ERROR) {
        printf("[ERROR]  listen() failed with error: %d\n", WSAGetLastError());
        closesocket(server_socket);
        WSACleanup();
        return 1;
    }
    printf("[LISTEN] Server listening on http://localhost:8080 (Ctrl+C to stop)\n");
    printf("----------------------------------------------------------------\n");

    while (1) {
        struct sockaddr_in client_addr = {0};
        int client_len = sizeof(client_addr);

        SOCKET client_socket = accept(server_socket, (struct sockaddr *)&client_addr, &client_len);
        if (client_socket == INVALID_SOCKET) {
            printf("[ERROR]  accept() failed with error: %d\n", WSAGetLastError());
            continue;
        }

        char client_ip[INET_ADDRSTRLEN] = "unknown";
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
        printf("[ACCEPT] Client connected: %s:%u -> dispatching worker\n",
               client_ip, ntohs(client_addr.sin_port));

        ClientContext *ctx = malloc(sizeof(ClientContext));
        if (ctx == NULL) {
            printf("[ERROR]  malloc() failed.\n");
            closesocket(client_socket);
            continue;
        }
        ctx->socket = client_socket;
        ctx->addr = client_addr;

        uintptr_t thread = _beginthreadex(NULL, 0, handle_client, ctx, 0, NULL);
        if (thread == 0) {
            printf("[ERROR]  _beginthreadex() failed.\n");
            free(ctx);
            closesocket(client_socket);
            continue;
        }

        CloseHandle((HANDLE)thread);
    }

    closesocket(server_socket);
    WSACleanup();
    return 0;
}