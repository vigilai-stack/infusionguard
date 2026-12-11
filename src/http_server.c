/* Sangeeta Sinha | VigilAI Solutions LLC */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "http_server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define IG_HTTP_BUF 4096
#define IG_HTTP_PATH_LEN 1024

static char g_root[IG_HTTP_PATH_LEN];
static int g_listen_fd = -1;
static pthread_t g_thread;
static volatile int g_running = 0;
static volatile int g_started = 0;

static const char *ig_http_content_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (strcmp(ext, ".html") == 0 || strcmp(ext, ".htm") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0) return "text/css";
    if (strcmp(ext, ".js") == 0) return "application/javascript";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".webp") == 0) return "image/webp";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".svg") == 0) return "image/svg+xml";
    return "application/octet-stream";
}

static void ig_http_reply(int fd, int code, const char *reason,
                          const char *content_type, const char *body, size_t len) {
    char header[512];
    int n = snprintf(header, sizeof(header),
                     "HTTP/1.1 %d %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %zu\r\n"
                     "Connection: close\r\n"
                     "\r\n",
                     code, reason, content_type, len);
    if (n > 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = send(fd, header + off, (size_t)(n - off), 0);
            if (w <= 0) return;
            off += w;
        }
    }
    if (body && len > 0) {
        size_t off = 0;
        while (off < len) {
            ssize_t w = send(fd, body + off, len - off, 0);
            if (w <= 0) return;
            off += (size_t)w;
        }
    }
}

static void ig_http_reply_text(int fd, int code, const char *reason, const char *text) {
    ig_http_reply(fd, code, reason, "text/plain", text, strlen(text));
}

/* Decode %XX sequences in place. Invalid sequences are left as-is. */
static void ig_http_url_decode(char *s) {
    char *r = s;
    char *w = s;
    while (*r) {
        if (r[0] == '%' && r[1] && r[2]) {
            char hex[3] = { r[1], r[2], '\0' };
            char *end = NULL;
            long v = strtol(hex, &end, 16);
            if (end && *end == '\0') {
                *w++ = (char)v;
                r += 3;
                continue;
            }
        }
        *w++ = *r++;
    }
    *w = '\0';
}

static void ig_http_handle(int fd) {
    char buf[IG_HTTP_BUF];
    ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) return;
    buf[n] = '\0';

    char method[16];
    char raw_path[IG_HTTP_PATH_LEN];
    if (sscanf(buf, "%15s %1023s", method, raw_path) != 2) {
        ig_http_reply_text(fd, 400, "Bad Request", "bad request\n");
        return;
    }
    if (strcmp(method, "GET") != 0) {
        ig_http_reply_text(fd, 405, "Method Not Allowed", "only GET is supported\n");
        return;
    }

    /* Drop any query string, then decode, then reject escapes. The
       decode step matters: an encoded ".." must be caught too. */
    char *q = strchr(raw_path, '?');
    if (q) *q = '\0';
    ig_http_url_decode(raw_path);
    if (strstr(raw_path, "..")) {
        ig_http_reply_text(fd, 403, "Forbidden", "path not allowed\n");
        return;
    }

    const char *rel = raw_path;
    if (rel[0] == '/') rel++;
    if (rel[0] == '\0') rel = "dashboard/index.html";

    char path[IG_HTTP_PATH_LEN * 2];
    if (snprintf(path, sizeof(path), "%s/%s", g_root, rel) >= (int)sizeof(path)) {
        ig_http_reply_text(fd, 414, "URI Too Long", "path too long\n");
        return;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        ig_http_reply_text(fd, 404, "Not Found", "not found\n");
        return;
    }
    struct stat st;
    if (fstat(fileno(fp), &st) != 0 || !S_ISREG(st.st_mode)) {
        fclose(fp);
        ig_http_reply_text(fd, 404, "Not Found", "not found\n");
        return;
    }

    char header[512];
    int hn = snprintf(header, sizeof(header),
                      "HTTP/1.1 200 OK\r\n"
                      "Content-Type: %s\r\n"
                      "Content-Length: %lld\r\n"
                      "Connection: close\r\n"
                      "\r\n",
                      ig_http_content_type(path), (long long)st.st_size);
    if (hn > 0) {
        ssize_t off = 0;
        while (off < hn) {
            ssize_t w = send(fd, header + off, (size_t)(hn - off), 0);
            if (w <= 0) { fclose(fp); return; }
            off += w;
        }
    }
    char chunk[IG_HTTP_BUF];
    size_t got;
    while ((got = fread(chunk, 1, sizeof(chunk), fp)) > 0) {
        size_t off = 0;
        while (off < got) {
            ssize_t w = send(fd, chunk + off, got - off, 0);
            if (w <= 0) { fclose(fp); return; }
            off += (size_t)w;
        }
    }
    fclose(fp);
}

static void *ig_http_thread(void *arg) {
    (void)arg;
    while (g_running) {
        struct sockaddr_in addr;
        socklen_t addr_len = sizeof(addr);
        int fd = accept(g_listen_fd, (struct sockaddr *)&addr, &addr_len);
        if (fd < 0) {
            if (g_running && (errno == EINTR || errno == EAGAIN)) continue;
            break;
        }
        ig_http_handle(fd);
        close(fd);
    }
    return NULL;
}

int ig_http_start(const char *root_dir, unsigned short port) {
    if (g_started) return -1;
    if (!root_dir || !root_dir[0]) return -1;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        fprintf(stderr, "http server: socket failed: %s\n", strerror(errno));
        return -1;
    }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "http server: cannot bind 127.0.0.1:%u: %s\n",
                (unsigned)port, strerror(errno));
        close(fd);
        return -1;
    }
    if (listen(fd, 4) != 0) {
        fprintf(stderr, "http server: listen failed: %s\n", strerror(errno));
        close(fd);
        return -1;
    }

    if (snprintf(g_root, sizeof(g_root), "%s", root_dir) >= (int)sizeof(g_root)) {
        fprintf(stderr, "http server: root directory path too long\n");
        close(fd);
        return -1;
    }
    /* Drop a trailing slash so paths join cleanly. */
    size_t len = strlen(g_root);
    while (len > 1 && g_root[len - 1] == '/') g_root[--len] = '\0';

    g_listen_fd = fd;
    g_running = 1;
    if (pthread_create(&g_thread, NULL, ig_http_thread, NULL) != 0) {
        fprintf(stderr, "http server: cannot start thread: %s\n", strerror(errno));
        g_running = 0;
        close(fd);
        g_listen_fd = -1;
        return -1;
    }
    g_started = 1;
    return 0;
}

void ig_http_stop(void) {
    if (!g_started) return;
    g_running = 0;
    if (g_listen_fd >= 0) {
        shutdown(g_listen_fd, SHUT_RDWR);
        close(g_listen_fd);
        g_listen_fd = -1;
    }
    pthread_join(g_thread, NULL);
    g_started = 0;
}
