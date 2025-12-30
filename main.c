#include <errno.h>
#include <pthread.h>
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
void *handle_client(void *arg);
const char *get_mime_type(const char *path);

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

    printf("Multi-threaded Server listening on port %d...\n", PORT);

    while (keep_running) {
        int new_socket = accept(server_fd, (struct sockaddr *) &address, (socklen_t *) &addrlen);

        if (new_socket < 0) {
            if (errno == EINTR) break; // Exit loop if Ctrl+C pressed
            perror("accept failed");
            continue;
        }

        // 3. Thread Spawning Logic
        // We malloc the socket descriptor so each thread gets its own copy
        int *pclient = malloc(sizeof(int));
        *pclient = new_socket;

        pthread_t thread_id;
        if (pthread_create(&thread_id, NULL, handle_client, pclient) != 0) {
            perror("Could not create thread");
            free(pclient);
            close(new_socket);
        } else {
            // Detach so the thread cleans itself up automatically when finished
            pthread_detach(thread_id);
        }
    }

    printf("\nShutting down server...\n");
    close(server_fd);
    return 0;
}

void *handle_client(void *arg) {
    int new_socket = *((int *)arg);
    free(arg); // Clean up the malloc'd int from main

    char buffer[30000] = {0};
    read(new_socket, buffer, 30000);

    char request_copy[30000];
    strcpy(request_copy, buffer);

    char *method = strtok(request_copy, " ");
    char *uri = strtok(NULL, " ");

    if (method && uri) {
        // 1. Look for the '?' character
        char *query_string = strchr(uri, '?');

        if (query_string != NULL) {
            // Split the string!
            // Replace '?' with '\0'. Now 'uri' ends right before the parameters.
            *query_string = '\0';

            // Move the pointer forward by one to point at the actual data
            query_string++;

            printf("Detected Query Params: %s\n", query_string);

            // Simple Parser: Look for 'name='
            char *name_param = strstr(query_string, "name=");
            if (name_param) {
                // Move pointer past "name=" (5 chars)
                char *name_value = name_param + 5;
                printf("User's Name is: %s\n", name_value);
            }
        }

        char file_path[256] = {0};
        if (strcmp(uri, "/") == 0) {
            strcpy(file_path, "index.html");
        } else {
            strncpy(file_path, uri + 1, sizeof(file_path) - 1);
        }

        char header_buffer[1024];
        long file_size;
        char *file_contents = NULL;

        // Security check
        if (file_path[0] != '/' && file_path[0] != '\\' && strstr(file_path, "..") == NULL) {
            file_contents = read_file(file_path, &file_size);
        }

        if (file_contents == NULL) {
            file_contents = read_file("404.html", &file_size);
            if (file_contents == NULL) {
                char *fallback = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot Found";
                write(new_socket, fallback, strlen(fallback));
            } else {
                // Inside handle_client, where you build the headers
                const char *content_type = get_mime_type(file_path);

                snprintf(header_buffer, sizeof(header_buffer),
                         "HTTP/1.1 404 Not Found\r\n"
                         "Content-Type: %s\r\n"
                         "Content-Length: %ld\r\n"
                         "\r\n",
                         content_type, file_size);
                write(new_socket, header_buffer, strlen(header_buffer));
                write(new_socket, file_contents, file_size);
                free(file_contents);
            }
        } else {
            // Inside handle_client, where you build the headers
            const char *content_type = get_mime_type(file_path);

            snprintf(header_buffer, sizeof(header_buffer),
                     "HTTP/1.1 200 OK\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %ld\r\n"
                     "\r\n",
                     content_type, file_size);
            write(new_socket, header_buffer, strlen(header_buffer));
            write(new_socket, file_contents, file_size);
            free(file_contents);
        }
    }

    close(new_socket);
    return NULL;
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

const char *get_mime_type(const char *path) {
    const char *ext = strrchr(path, '.');

    if (!ext) return "application/octet-stream"; // Default for unknown files

    if (strcasecmp(ext, ".html") == 0 || strcasecmp(ext, ".htm") == 0) return "text/html";
    if (strcasecmp(ext, ".css") == 0) return "text/css";
    if (strcasecmp(ext, ".js") == 0) return "application/javascript";
    if (strcasecmp(ext, ".png") == 0) return "image/png";
    if (strcasecmp(ext, ".jpg") == 0 || strcasecmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcasecmp(ext, ".gif") == 0) return "image/gif";
    if (strcasecmp(ext, ".ico") == 0) return "image/x-icon";

    return "text/plain";
}

void handle_sigint(int sig) {
    keep_running = 0;
}
