#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <regex.h>
#include <unistd.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <openssl/ssl.h>
#include <openssl/err.h>

#define BUFFER_SIZE 8192
#define MAX_REDIRECTS 5

void parse_url(const char *url, char *host, char *path, int *port, int *use_ssl) {
    if (strncmp(url, "https://", 8) == 0) {
        *use_ssl = 1;
        *port = 443;
        sscanf(url + 8, "%[^/]%s", host, path);
    } else if (strncmp(url, "http://", 7) == 0) {
        *use_ssl = 0;
        *port = 80;
        sscanf(url + 7, "%[^/]%s", host, path);
    } else {
        fprintf(stderr, "Invalid URL format.\n");
        exit(1);
    }
    if (strlen(path) == 0) strcpy(path, "/");
}

int create_socket(const char *host, int port) {
    struct hostent *he = gethostbyname(host);
    if (!he) {
        perror("gethostbyname");
        exit(1);
    }

    int sockfd;
    struct sockaddr_in server_addr = {
        .sin_family = AF_INET,
        .sin_port = htons(port)
    };
    memcpy(&server_addr.sin_addr, he->h_addr, he->h_length);

    if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket");
        exit(1);
    }

    if (connect(sockfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        exit(1);
    }

    return sockfd;
}

SSL *create_ssl_connection(int sockfd, SSL_CTX **ctx) {
    SSL_library_init();
    SSL_load_error_strings();
    OpenSSL_add_all_algorithms();
    *ctx = SSL_CTX_new(TLS_client_method());
    if (!*ctx) {
        perror("SSL_CTX_new");
        exit(1);
    }
    SSL *ssl = SSL_new(*ctx);
    SSL_set_fd(ssl, sockfd);
    if (SSL_connect(ssl) != 1) {
        ERR_print_errors_fp(stderr);
        exit(1);
    }
    return ssl;
}

void send_request(int sockfd, SSL *ssl, int use_ssl, const char *host, const char *path) {
    char request[1024];
    sprintf(request, "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
    if (use_ssl) {
        SSL_write(ssl, request, strlen(request));
    } else {
        send(sockfd, request, strlen(request), 0);
    }
}

int read_response(int sockfd, SSL *ssl, int use_ssl, char **body_out, char *status_code, char *location) {
    char buffer[BUFFER_SIZE];
    int bytes;
    char *response = malloc(1);
    int total = 0;
    response[0] = '\0';

    while ((bytes = use_ssl ? SSL_read(ssl, buffer, BUFFER_SIZE) : recv(sockfd, buffer, BUFFER_SIZE, 0)) > 0) {
        response = realloc(response, total + bytes + 1);
        memcpy(response + total, buffer, bytes);
        total += bytes;
        response[total] = '\0';
    }

    sscanf(response, "HTTP/1.%*c %s", status_code);

    char *loc_ptr = strstr(response, "Location: ");
    if (loc_ptr) {
        sscanf(loc_ptr, "Location: %s\r\n", location);
        printf("Location %s\n",location);
        printf("Status Code: %s",status_code);
    }

    char *body = strstr(response, "\r\n\r\n");
    if (body) {
        *body = '\0';
        printf("=== HEADER ===\n%s\n", response);
        body += 4;
        *body_out = strdup(body);
    } else {
        printf("=== HEADER ===\n%s\n", response);
        *body_out = strdup("");
    }

    free(response);
    return 0;
}

void save_to_file(const char *filename, const char *data) {
    FILE *fp = fopen(filename, "w");
    if (!fp) {
        perror("fopen");
        return;
    }
    fwrite(data, 1, strlen(data), fp);
    fclose(fp);
}

char *get_filename_from_path(const char *path) {
    const char *last_slash = strrchr(path, '/');
    if (last_slash && *(last_slash + 1) != '\0') {
        return strdup(last_slash + 1);
    }
    return strdup("resource.bin");
}

void download_resource(const char *resource_url, const char *original_host, int original_ssl) {
    char host[128], path[256], full_url[512], status[8], location[256] = {0};
    int port, use_ssl;
    char *body = NULL;

    if (strncmp(resource_url, "http", 4) == 0) {
        strncpy(full_url, resource_url, sizeof(full_url));
    } else {
        snprintf(full_url, sizeof(full_url), "%s://%s%s",
                 original_ssl ? "https" : "http", original_host,
                 resource_url[0] == '/' ? resource_url : "/");
    }

    parse_url(full_url, host, path, &port, &use_ssl);
    int sockfd = create_socket(host, port);

    SSL_CTX *ctx = NULL;
    SSL *ssl = NULL;
    if (use_ssl) ssl = create_ssl_connection(sockfd, &ctx);

    send_request(sockfd, ssl, use_ssl, host, path);
    read_response(sockfd, ssl, use_ssl, &body, status, location);

    if (strncmp(status, "200", 3) == 0) {
        char *filename = get_filename_from_path(path);
        save_to_file(filename, body);
        printf("Resource saved to %s\n", filename);
        free(filename);
    }

    if (use_ssl) {
        SSL_shutdown(ssl);
        SSL_free(ssl);
        SSL_CTX_free(ctx);
    }
    close(sockfd);
    free(body);
}

void download_resources(const char *html, const char *host, int use_ssl) {
    regex_t regex;
    regcomp(&regex, "(src|href)=\"\\([^\"]*\\)\"", REG_EXTENDED);
    regmatch_t pmatch[3];
    const char *cursor = html;

    while (regexec(&regex, cursor, 3, pmatch, 0) == 0) {
        char resource[512];
        int len = pmatch[2].rm_eo - pmatch[2].rm_so;
        strncpy(resource, cursor + pmatch[2].rm_so, len);
        resource[len] = '\0';

        // Skip invalid schemes
        if (strncmp(resource, "data:", 5) == 0 || strncmp(resource, "javascript:", 11) == 0) {
            cursor += pmatch[0].rm_eo;
            continue;
        }

        // Filter by useful extensions
        const char *exts[] = {".js", ".css", ".png", ".jpg", ".jpeg", ".gif", ".svg", ".ico", NULL};
        int should_download = 0;
        for (int i = 0; exts[i]; ++i) {
            if (strstr(resource, exts[i]) != NULL) {
                should_download = 1;
                break;
            }
        }
        if (!should_download) {
            cursor += pmatch[0].rm_eo;
            continue;
        }

        printf("Found resource: %s\n", resource);
        download_resource(resource, host, use_ssl);
        cursor += pmatch[0].rm_eo;
    }

    regfree(&regex);
}

int main() {
    char url[256], host[128] = {0}, path[128] = "/", status[8], location[256] = {0};
    int port, use_ssl, redirects = 0;
    char *html = NULL;

    printf("Enter URL: ");
    scanf("%s", url);

    while (redirects < MAX_REDIRECTS) {
        parse_url(url, host, path, &port, &use_ssl);

        int sockfd = create_socket(host, port);
        SSL_CTX *ctx = NULL;
        SSL *ssl = NULL;

        if (use_ssl) ssl = create_ssl_connection(sockfd, &ctx);
        send_request(sockfd, ssl, use_ssl, host, path);
        read_response(sockfd, ssl, use_ssl, &html, status, location);

        printf("Status: %s\n", status);
        if (strncmp(status, "301", 3) == 0 || strncmp(status, "302", 3) == 0) {
            printf("Redirected to: %s\n", location);
            strcpy(url, location);
            redirects++;
            if (use_ssl) {
                SSL_shutdown(ssl);
                SSL_free(ssl);
                SSL_CTX_free(ctx);
            }
            close(sockfd);
            free(html);
            continue;
        }

        save_to_file("example.html", html);
        printf("HTML content saved to example.html\nOpening in browser...\n");
        system("xdg-open example.html");

        download_resources(html, host, use_ssl);

        if (use_ssl) {
            SSL_shutdown(ssl);
            SSL_free(ssl);
            SSL_CTX_free(ctx);
        }
        close(sockfd);
        free(html);
        break;
    }

    return 0;
}
