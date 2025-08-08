#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <arpa/inet.h>

#define PORT 9000
#define BUFFER_SIZE 1024

int client_socket;

void* receive_func(void* arg) {
    char buffer[BUFFER_SIZE];
    while (1) {
        memset(buffer, 0, BUFFER_SIZE);
        int n = recv(client_socket, buffer, BUFFER_SIZE, 0);
        if (n <= 0 || strncmp(buffer, "exit", 4) == 0) {
            printf("\nClient disconnected.\n");
            exit(0);
        }
        printf("\nClient: %s", buffer);
        printf("You: ");
        fflush(stdout);
    }
    return NULL;
}

int main() {
    int server_socket;
    struct sockaddr_in server_addr, client_addr;
    socklen_t addr_len = sizeof(client_addr);
    char buffer[BUFFER_SIZE];

    server_socket = socket(AF_INET, SOCK_STREAM, 0);

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);
    server_addr.sin_addr.s_addr = INADDR_ANY;

    bind(server_socket, (struct sockaddr*)&server_addr, sizeof(server_addr));
    listen(server_socket, 1);
    printf("TCP Chat Server started. Waiting for connection...\n");

    client_socket = accept(server_socket, (struct sockaddr*)&client_addr, &addr_len);
    printf("Client connected.\n");

    pthread_t recv_thread;
    pthread_create(&recv_thread, NULL, receive_func, NULL);

    while (1) {
        printf("You: ");
        fgets(buffer, BUFFER_SIZE, stdin);
        send(client_socket, buffer, strlen(buffer), 0);
        if (strncmp(buffer, "exit", 4) == 0) break;
    }

    close(client_socket);
    close(server_socket);
    return 0;
}
