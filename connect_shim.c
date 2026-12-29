// LD_PRELOAD shim: intercept connect() to Lightning/Electrum ports and
// tunnel them through the VM egress proxy with HTTP CONNECT.
// Env: SHIM_PROXY_HOST, SHIM_PROXY_PORT, SHIM_PROXY_AUTH (base64, may be empty)
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static const char *lookup_host(const char *ip);
static int (*real_connect)(int, const struct sockaddr *, socklen_t) = NULL;

static int is_target_port(int port) {
    return port == 9735 || port == 51002 || port == 993;
}

int connect(int fd, const struct sockaddr *addr, socklen_t len) {
    if (!real_connect)
        real_connect = dlsym(RTLD_NEXT, "connect");
    if (!addr || addr->sa_family != AF_INET)
        return real_connect(fd, addr, len);
    const struct sockaddr_in *sin = (const struct sockaddr_in *)addr;
    int port = ntohs(sin->sin_port);
    if (!is_target_port(port))
        return real_connect(fd, addr, len);

    const char *phost = getenv("SHIM_PROXY_HOST");
    const char *pport = getenv("SHIM_PROXY_PORT");
    const char *pauth = getenv("SHIM_PROXY_AUTH");
    if (!phost || !pport)
        return real_connect(fd, addr, len);

    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
    const char *target = lookup_host(ip);
    fprintf(stderr, "[shim] tunnelling %s (%s):%d via egress proxy\n", target, ip, port);

    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);

    struct sockaddr_in proxy;
    memset(&proxy, 0, sizeof(proxy));
    proxy.sin_family = AF_INET;
    proxy.sin_port = htons(atoi(pport));
    inet_pton(AF_INET, phost, &proxy.sin_addr);
    if (real_connect(fd, (struct sockaddr *)&proxy, sizeof(proxy)) != 0) {
        int e = errno;
        fcntl(fd, F_SETFL, flags);
        errno = e;
        return -1;
    }

    char req[1024];
    int n;
    if (pauth && pauth[0])
        n = snprintf(req, sizeof(req),
                     "CONNECT %s:%d HTTP/1.1\r\nHost: %s:%d\r\n"
                     "Proxy-Authorization: Basic %s\r\n\r\n",
                     target, port, target, port, pauth);
    else
        n = snprintf(req, sizeof(req),
                     "CONNECT %s:%d HTTP/1.1\r\nHost: %s:%d\r\n\r\n",
                     target, port, target, port);
    if (send(fd, req, n, 0) != n) {
        fcntl(fd, F_SETFL, flags);
        errno = ECONNRESET;
        return -1;
    }

    char resp[8192];
    int total = 0;
    while (total < (int)sizeof(resp) - 1) {
        int r = recv(fd, resp + total, sizeof(resp) - 1 - total, 0);
        if (r <= 0) break;
        total += r;
        resp[total] = '\0';
        if (strstr(resp, "\r\n\r\n")) break;
    }
    resp[total] = '\0';
    // Note: any bytes after the header terminator would be tunnel payload;
    // CONNECT responses here carry none before the peer speaks first.
    if (!strstr(resp, " 200 ")) {
        fprintf(stderr, "[shim] CONNECT %s:%d failed: %.60s\n", ip, port, resp);
        fcntl(fd, F_SETFL, flags);
        errno = ECONNREFUSED;
        return -1;
    }
    fprintf(stderr, "[shim] CONNECT %s:%d ok\n", ip, port);
    fcntl(fd, F_SETFL, flags);
    return 0;
}

// --- hostname mapping: VM DNS returns fake 198.18.x.x IPs; remember which
// hostname each fake IP came from so CONNECT can use the real hostname.
#include <netdb.h>
#include <pthread.h>
static struct { char ip[INET_ADDRSTRLEN]; char host[256]; } hostmap[64];
static int hostmap_len = 0;
static pthread_mutex_t hostmap_mu = PTHREAD_MUTEX_INITIALIZER;
static int (*real_getaddrinfo)(const char *, const char *,
                               const struct addrinfo *,
                               struct addrinfo **) = NULL;

int getaddrinfo(const char *node, const char *service,
                const struct addrinfo *hints, struct addrinfo **res) {
    if (!real_getaddrinfo)
        real_getaddrinfo = dlsym(RTLD_NEXT, "getaddrinfo");
    int rc = real_getaddrinfo(node, service, hints, res);
    if (rc == 0 && node && res && *res) {
        for (struct addrinfo *ai = *res; ai; ai = ai->ai_next) {
            if (ai->ai_family != AF_INET) continue;
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET,
                      &((struct sockaddr_in *)ai->ai_addr)->sin_addr,
                      ip, sizeof(ip));
            pthread_mutex_lock(&hostmap_mu);
            int found = 0;
            for (int i = 0; i < hostmap_len; i++)
                if (strcmp(hostmap[i].ip, ip) == 0) found = 1;
            if (!found && hostmap_len < 64) {
                strncpy(hostmap[hostmap_len].ip, ip, sizeof(hostmap[0].ip) - 1);
                strncpy(hostmap[hostmap_len].host, node,
                        sizeof(hostmap[0].host) - 1);
                hostmap_len++;
            }
            pthread_mutex_unlock(&hostmap_mu);
        }
    }
    return rc;
}

static const char *lookup_host(const char *ip) {
    static __thread char buf[256];
    pthread_mutex_lock(&hostmap_mu);
    for (int i = 0; i < hostmap_len; i++) {
        if (strcmp(hostmap[i].ip, ip) == 0) {
            strncpy(buf, hostmap[i].host, sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            pthread_mutex_unlock(&hostmap_mu);
            return buf;
        }
    }
    pthread_mutex_unlock(&hostmap_mu);
    return ip;
}
