#include "net_utils.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>

void trim_crlf(char *s) {
    if (!s) return;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[n - 1] = '\0';
        n--;
    }
}

int is_valid_token(const char *s, size_t max_len) {
    if (!s) return 0;
    size_t len = strlen(s);
    if (len == 0 || len >= max_len) return 0;
    for (size_t i = 0; i < len; i++) {
        if (isspace((unsigned char)s[i])) return 0;
    }
    return 1;
}

ssize_t send_all(int sock, const void *buf, size_t len) {
    const char *p = (const char *)buf;
    size_t total = 0;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    while (total < len) {
        ssize_t s = send(sock, p + total, len - total, flags);
        if (s < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (s == 0) return -1;
        total += (size_t)s;
    }
    return (ssize_t)total;
}

ssize_t send_str(int sock, const char *s) {
    if (!s) return 0;
    return send_all(sock, s, strlen(s));
}

int get_peer_ip(int sock, char *ip_buf, size_t ip_len) {
    if (!ip_buf || ip_len == 0) return -1;
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    memset(&addr, 0, sizeof(addr));
    if (getpeername(sock, (struct sockaddr *)&addr, &len) < 0) {
        strncpy(ip_buf, "unknown", ip_len - 1);
        ip_buf[ip_len - 1] = '\0';
        return -1;
    }
    if (!inet_ntop(AF_INET, &addr.sin_addr, ip_buf, (socklen_t)ip_len)) {
        strncpy(ip_buf, "unknown", ip_len - 1);
        ip_buf[ip_len - 1] = '\0';
        return -1;
    }
    return 0;
}

int set_socket_keepalive(int sock) {
    int opt = 1;
    return setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
}

int set_socket_recv_timeout(int sock, int timeout_sec) {
    struct timeval tv;
    tv.tv_sec = timeout_sec;
    tv.tv_usec = 0;
    return setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}

int ensure_dir(const char *path) {
    if (!path || path[0] == '\0') return -1;
    if (mkdir(path, 0755) == 0) return 0;
    if (errno == EEXIST) return 0;
    return -1;
}
