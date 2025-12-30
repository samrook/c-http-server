#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define PORT 8081

char *read_file(const char *filename, long *file_size);
void handle_sigint(int sig);

volatile sig_atomic_t keep_running = 1;

int main() {
    struct sigaction sa;
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // CRITICAL: Do NOT use SA_RESTART
    sigaction(SIGINT, &sa, NULL);

    int server_fd;
    struct sockaddr_in address;
    int addrlen = sizeof(address);

    // 1. Create socket file descriptor
    // AF_INET = IPv4, SOCK_STREAM = TCP
    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) == 0) {
        perror("socket failed");
        exit(EXIT_FAILURE);
    }

    // 2.a - Attach socket to the port 8080
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY; // Listen on all network interfaces
    address.sin_port = htons(PORT);       // Host To Network Short (endianness conversion)

    // 2.b - Allow the port and address to be reused as soon as they are no longer used by this process
    const int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt));

    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    // 3. Wait for clients
    if (listen(server_fd, 3) < 0) {
        perror("listen");
        exit(EXIT_FAILURE);
    }

    printf("Server listening on port %d...\n", PORT);

    while (keep_running) {
        printf("\n+++++++ Waiting for new connection ++++++++\n");

        const int new_socket = accept(server_fd, (struct sockaddr *) &address, (socklen_t *) &addrlen);

        // This blocks until a browser connects
        if (new_socket < 0) {
            if (errno == EINTR) {
                // This is where we go if Ctrl+C was pressed!
                printf("\nShutting down server gracefully...\n");
                break;
            }
            perror("accept failed");
            continue;
        }

        // Read the request (optional for now, but good to see it)
        char buffer[30000] = {0};
        read(new_socket, buffer, 30000);

        // Make a copy because strtok modifies the string
        char request_copy[30000];
        strcpy(request_copy, buffer);

        // 1. Get the Method (e.g., "GET")
        char *method = strtok(request_copy, " ");

        // 2. Get the URI (e.g., "/index.html")
        char *uri = strtok(NULL, " "); // NULL here tells strtok to continue where it left off

        // 3. Get the Version (e.g., "HTTP/1.1")
        char *version = strtok(NULL, "\r\n");

        if (method && uri) {
            printf("Method: %s\n", method);
            printf("URI: %s\n", uri);
            printf("Version: %s\n", version);

            char file_path[256] = {0};

            // 1. Simple Routing: Map URI to a filename
            if (strcmp(uri, "/") == 0) {
                strcpy(file_path, "index.html");
            } else {
                // Skip the leading '/' from the URI to get the filename
                // e.g., "/about.html" becomes "about.html"
                strncpy(file_path, uri + 1, sizeof(file_path) - 1);
            }

            // 2. Attempt to read the requested file
            char header_buffer[1024];
            long file_size;
            char *file_contents = NULL;

            // Security check
            if (file_path[0] != '/' && file_path[0] != '\\' && strstr(file_path, "..") == NULL) {
                file_contents = read_file(file_path, &file_size);
            }

            if (file_contents == NULL) {
                // Attempt to load 404.html
                file_contents = read_file("404.html", &file_size);

                // If even 404.html is missing, send a hardcoded fallback
                if (file_contents == NULL) {
                    printf("404: %s not found, and neither was the error page. Sending hardcoded error message.\n", file_path);

                    char *fallback = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot Found";
                    write(new_socket, fallback, strlen(fallback));
                } else {
                    printf("404: %s not found. Sending error page.\n", file_path);

                    snprintf(header_buffer, sizeof(header_buffer),
                             "HTTP/1.1 404 Not Found\r\nContent-Type: text/html\r\nContent-Length: %ld\r\n\r\n", file_size);
                    write(new_socket, header_buffer, strlen(header_buffer));
                    write(new_socket, file_contents, file_size);
                    free(file_contents);
                }
            } else {
                // 200 OK Logic...
                snprintf(header_buffer, sizeof(header_buffer),
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: text/html\r\n"
                        "Content-Length: %ld\r\n"
                        "\r\n", file_size);

                write(new_socket, header_buffer, strlen(header_buffer));
                write(new_socket, file_contents, file_size);
                free(file_contents);
            }
        }

        // CRITICAL: Close the connection so the browser knows the request is finished
        close(new_socket);
    }

    // Technically unreachable now, but good practice
    close(server_fd);
    return 0;
}

char *read_file(const char *filename, long *file_size) {
    printf("Attempting to read file: %s\n", filename);

    // 1. Open file in "read binary" mode ("rb")
    FILE *fp = fopen(filename, "rb");
    if (fp == NULL) {
        perror("Error opening file");
        return NULL;
    }

    // 2. Find the file size
    fseek(fp, 0, SEEK_END); // Jump to the end of the file
    *file_size = ftell(fp); // Get current position (which is the size in bytes)
    rewind(fp);             // Jump back to the beginning

    printf("File found. Size: %ld bytes\n", *file_size);

    // 3. Allocate memory on the heap
    // We add +1 for a null-terminator, just to be safe, though it's not strictly needed for binary data.
    char *buffer = (char *)malloc(*file_size + 1);
    if (buffer == NULL) {
        perror("Memory allocation failed");
        fclose(fp); // Close the file handle before returning!
        return NULL;
    }

    // 4. Read file contents into the buffer
    // fread returns the number of items read. We check if it matches file_size.
    if (fread(buffer, 1, *file_size, fp) != (size_t)*file_size) {
        perror("Error reading file contents");
        free(buffer); // Free memory before returning!
        fclose(fp);   // Close file handle!
        return NULL;
    }

    // Null-terminate the buffer, just in case it's treated as a string later.
    buffer[*file_size] = '\0';

    // 5. Close file handle
    fclose(fp);

    printf("File read successfully into memory address: %p\n", (void*)buffer);
    return buffer;
}

void handle_sigint(int sig) {
    keep_running = 0;
}
