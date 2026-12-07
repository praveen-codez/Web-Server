# C HTTP/1.1 Web Server (Winsock2)

A multi-threaded HTTP/1.1 static file web server built from scratch in C on Windows using the native Winsock2 API—no frameworks, no external libraries. Built to understand what actually happens beneath high-level web frameworks, from raw TCP sockets and byte ordering to binary file streaming and concurrency.

## Features

- **Raw TCP & HTTP/1.1 Parsing:** Parses incoming `METHOD PATH VERSION` request lines with width-bounded `sscanf()` and handles standard status codes (`200`, `400`, `403`, `404`, `405`, `414`, `500`).
- **Static Binary File Serving:** Serves HTML, CSS, JavaScript, and binary assets (PNG, JPEG, ICO, etc.) from a `public/` directory using binary mode (`"rb"`) and separate header/body transmissions so null bytes (`0x00`) never truncate files.
- **MIME Type Detection:** Resolves `Content-Type` headers from file extensions via `strrchr()`, falling back to `application/octet-stream`.
- **Directory Traversal Protection:** Blocks `..` and `\` in request paths with `403 Forbidden` to keep file access confined to `public/`.
- **Reliable Partial-Send Loop (`send_all`):** Loops over `send()` using pointer arithmetic so large payloads finish transmitting even when the OS kernel send buffer fills up.
- **Fast Restarts (`SO_REUSEADDR`):** Configures socket reuse before `bind()` to avoid `TIME_WAIT` port lockouts during development.
- **Concurrent Multi-Threading (`_beginthreadex`):** Spawns a detached worker thread per client connection with heap-allocated socket handoffs to prevent stack race conditions across concurrent `accept()` calls.

## Project Structure

```text
.
├── web_server.c        # Server source code
├── public/             # Static files served over HTTP
│   ├── index.html
│   ├── style.css
│   └── test.png
└── README.md
```

## Prerequisites

- Windows 10 / 11
- GCC via MinGW-w64 / MSYS2 (UCRT64) with Winsock2 (`-lws2_32`)

## Build & Run

Clone the repository and compile with warnings enabled:

```powershell
git clone [https://github.com/](https://github.com/)<your-username>/<repo-name>.git
cd <repo-name>
gcc -Wall -Wextra .\web_server.c -o web_server.exe -lws2_32
```

Start the server:

```powershell
.\web_server.exe
```

Open `http://localhost:8080` in your browser. The root path `/` maps automatically to `public/index.html`.

## Testing

Verify status codes, parallel multi-threaded handling, and directory traversal protection from a second PowerShell terminal using `curl.exe`:

```powershell
curl.exe -Z -s -o NUL -w "%{url_effective} -> %{http_code}\n" `
  http://localhost:8080/ `
  http://localhost:8080/style.css `
  http://localhost:8080/test.png `
  http://localhost:8080/doesnotexist `
  --path-as-is http://localhost:8080/../web_server.c
```

Expected output:

```text
http://localhost:8080/ -> 200
http://localhost:8080/style.css -> 200
http://localhost:8080/test.png -> 200
http://localhost:8080/doesnotexist -> 404
http://localhost:8080/../web_server.c -> 403
```

In the server terminal, each request logs the Windows Thread ID handling it:

```text
[Thread 14208] GET / (HTTP/1.1)
[Thread 9844] GET /style.css (HTTP/1.1)
[Thread 18112] GET /test.png (HTTP/1.1)
```

## Key Implementation Notes

- **Network Byte Order:** x86 CPUs store multi-byte integers in Little-Endian, while network protocols require Big-Endian. Port `8080` and `INADDR_ANY` are explicitly converted using `htons()` and `htonl()`.
- **Partial `send()` Handling:** A single `send()` call only guarantees handing off as many bytes as currently fit in the OS outbound buffer. `send_all()` advances the buffer pointer (`data + total_sent`) until every byte is transmitted.
- **Thread-Safe Socket Handoff:** Passing `&client_socket` from `main()` directly to `_beginthreadex()` causes a race condition if the next `accept()` overwrites that stack variable before the worker reads it. Each connection allocates a dedicated `SOCKET` on the heap, which the worker copies and frees immediately. Calling `CloseHandle()` detaches the thread without stopping it, preventing kernel handle leaks.
- **Binary Mode on Windows:** Files are opened with `"rb"` rather than `"r"` to prevent newline translation (`\r\n` to `\n`) and premature EOF stops on `0x1A` bytes inside images.
