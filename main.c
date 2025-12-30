#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define PORT 8081

int main() {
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

    while (1) {
        const char *hello = "HTTP/1.1 200 OK\nContent-Type: text/plain\nContent-Length: 12\n\nHello World!";
        printf("\n+++++++ Waiting for new connection ++++++++\n");

        const int new_socket = accept(server_fd, (struct sockaddr *) &address, (socklen_t *) &addrlen);

        // This blocks until a browser connects
        if (new_socket < 0) {
            perror("accept failed");
            continue; // Don't kill the server, just try to accept the next one
        }

        // Read the request (optional for now, but good to see it)
        char buffer[30000] = {0};
        read(new_socket, buffer, 30000);
        printf("--- Incoming Request ---\n%s\n------------------------\n", buffer);

        // Send the response
        write(new_socket, hello, strlen(hello));
        printf("------------------Hello message sent-------------------\n");

        // CRITICAL: Close the connection so the browser knows the request is finished
        close(new_socket);
    }

    // Technically unreachable now, but good practice
    close(server_fd);
    return 0;
}
