#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define BUFFER_SIZE 1024
#define MAX_CLIENTS 100

struct client_data {
    int sockfd;
    struct sockaddr_in client_addr;
    socklen_t addr_size;
    char buffer[BUFFER_SIZE];
};

// Global list of clients
struct sockaddr_in client_list[MAX_CLIENTS];
int client_count = 0;
pthread_mutex_t client_lock = PTHREAD_MUTEX_INITIALIZER;

// Helper to check if client is already known
int is_new_client(struct sockaddr_in *client) {
    for (int i = 0; i < client_count; ++i) {
        if (client->sin_addr.s_addr == client_list[i].sin_addr.s_addr &&
            client->sin_port == client_list[i].sin_port) {
            return 0;
        }
    }
    return 1;
}

// Thread function
void *handle_client(void *arg) {
    struct client_data *data = (struct client_data *)arg;

    printf("[Thread] Message from %s:%d -> %s",
           inet_ntoa(data->client_addr.sin_addr),
           ntohs(data->client_addr.sin_port),
           data->buffer);

    // Register client if new
    pthread_mutex_lock(&client_lock);
    if (is_new_client(&data->client_addr) && client_count < MAX_CLIENTS) {
        client_list[client_count++] = data->client_addr;
        printf("[+] New client registered: %s:%d\n",
               inet_ntoa(data->client_addr.sin_addr),
               ntohs(data->client_addr.sin_port));
    }
    pthread_mutex_unlock(&client_lock);

    // Broadcast message to all clients except sender
    pthread_mutex_lock(&client_lock);
    for (int i = 0; i < client_count; ++i) {
        if (client_list[i].sin_addr.s_addr != data->client_addr.sin_addr.s_addr ||
            client_list[i].sin_port != data->client_addr.sin_port) {
            sendto(data->sockfd, data->buffer, strlen(data->buffer), 0,
                   (struct sockaddr *)&client_list[i], sizeof(client_list[i]));
        }
    }
    pthread_mutex_unlock(&client_lock);

    free(data);
    pthread_exit(NULL);
}

int main() {
    int sockfd;
    struct sockaddr_in server_addr;
    pthread_t tid;

    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("Socket error");
        exit(1);
    }

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(9010);
    server_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(sockfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("Bind error");
        exit(1);
    }

    printf("[+] UDP Server (threaded broadcast) listening on port 8080\n");

    while (1) {
        struct client_data *data = malloc(sizeof(struct client_data));
        data->sockfd = sockfd;
        data->addr_size = sizeof(data->client_addr);
        memset(data->buffer, 0, BUFFER_SIZE);

        recvfrom(sockfd, data->buffer, BUFFER_SIZE, 0,
                 (struct sockaddr *)&data->client_addr, &data->addr_size);

        pthread_create(&tid, NULL, handle_client, data);
        pthread_detach(tid); // auto cleanup
    }

    close(sockfd);
    return 0;
}
