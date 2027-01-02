// halo3 - sockets, TLS, threads and files for reloaded/ (lan_host.h and live_host.h there), on the Switch and, for the
// tests, on Linux. BSD sockets and pthreads are the same on both. TLS is the console's own service, or OpenSSL.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "host.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <sys/random.h>
#endif

#include "reloaded/online/invite.h"
#include "reloaded/online/lan_host.h"
#include "reloaded/online/live_host.h"
#include "reloaded/kernel/storage.h"
#include "reloaded/xam/guide_ingame.h"
#include "reloaded/xam/xam_profile.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static halo3_online_config g_config;
static char g_port[8];

void halo3_online_configure(const halo3_online_config *config)
{
    g_config = *config;
    snprintf(g_port, sizeof(g_port), "%u", config->port ? config->port : 3074u);
}

// ---- settings: the other port reads them from its environment ----

const char *lan_host_getenv(const char *name)
{
    if (!strcmp(name, "HALO3_LIVE_SERVER"))
        return g_config.server;
    if (!strcmp(name, "HALO3_DATA") || !strcmp(name, "HALO_ONLINE_ACCOUNTS"))
        return g_config.data;
    if (!strcmp(name, "HALO3_GAMERTAG"))
        return g_config.name;
    if (!strcmp(name, "HALO3_RELEASE_VERSION"))
        return g_config.version;
    if (!strcmp(name, "HALO3_LAN_PORT"))
        return g_port;
    if (!strcmp(name, "HALO3_LAN_SLOTS"))
        return "4";
    if (!strcmp(name, "HALO3_LIVE_LOG"))
        return "1";
#ifndef __SWITCH__
    if (!strncmp(name, "HALO3_", 6))
        return getenv(name);  // the tests
#endif
    return 0;
}

void lan_host_log(const char *text)
{
    if (g_config.log)
        g_config.log(text);
}

// ---- UDP ----

int lan_host_startup(void) { return 0; }
int live_host_startup(void) { return 0; }

static struct sockaddr_in socket_address(unsigned int address, unsigned short port)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = htonl(address);
    return to;
}

static int set_nonblocking(int fd, int yes)
{
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return -1;
    return fcntl(fd, F_SETFL, yes ? flags | O_NONBLOCK : flags & ~O_NONBLOCK) == 0 ? 0 : -1;
}

int lan_host_open(unsigned short port, lan_host_socket *out)
{
    *out = LAN_HOST_NO_SOCKET;
    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0)
        return LAN_HOST_FAILED;
    int on = 1, size = 128 * 1024, urgent = 0xb8;  // routers put DSCP EF first
    if (set_nonblocking(fd, 1) != 0 || setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on)) != 0) {
        close(fd);
        return LAN_HOST_FAILED;
    }
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
    (void)setsockopt(fd, IPPROTO_IP, IP_TOS, &urgent, sizeof(urgent));
    const struct sockaddr_in local = socket_address(INADDR_ANY, port);
    if (bind(fd, (const struct sockaddr *)&local, sizeof(local)) != 0) {
        const int error = errno;
        close(fd);
        return error == EADDRINUSE || error == EACCES ? LAN_HOST_IN_USE : LAN_HOST_FAILED;
    }
    *out = fd;
    return LAN_HOST_OK;
}

void lan_host_close(lan_host_socket fd)
{
    if (fd != LAN_HOST_NO_SOCKET)
        close((int)fd);
}

int lan_host_send(lan_host_socket fd, const void *data, unsigned int size, unsigned int address, unsigned short port)
{
    const struct sockaddr_in to = socket_address(address, port);
    ssize_t sent;
    do
        sent = sendto((int)fd, data, size, MSG_NOSIGNAL, (const struct sockaddr *)&to, sizeof(to));
    while (sent < 0 && errno == EINTR);
    if (sent == (ssize_t)size)
        return LAN_HOST_OK;
    if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS))
        return LAN_HOST_WOULD_BLOCK;
    if (sent < 0 && (errno == EHOSTUNREACH || errno == ENETUNREACH || errno == EADDRNOTAVAIL))
        return LAN_HOST_UNREACHABLE;
    return LAN_HOST_FAILED;
}

int lan_host_wait_readable(lan_host_socket fd, unsigned int timeout_ms)
{
    struct pollfd p = { (int)fd, POLLIN, 0 };
    const int ready = poll(&p, 1, timeout_ms > 0x7fffffffu ? -1 : (int)timeout_ms);
    if (ready < 0)
        return errno == EINTR ? 0 : LAN_HOST_FAILED;
    return ready > 0;
}

int lan_host_receive(lan_host_socket fd, void *buffer, unsigned int size, unsigned int *address, unsigned short *port)
{
    for (;;) {
        struct sockaddr_in from;
        socklen_t from_size = sizeof(from);
        const ssize_t n = recvfrom((int)fd, buffer, size, 0, (struct sockaddr *)&from, &from_size);
        if (n >= 0) {
            if (from_size < sizeof(from) || from.sin_family != AF_INET)
                continue;
            *address = ntohl(from.sin_addr.s_addr);
            *port = ntohs(from.sin_port);
            return (int)n;
        }
        // An ICMP error that waited in the socket is not a datagram.
        if (errno == EINTR || errno == ECONNREFUSED || errno == EHOSTUNREACH || errno == ENETUNREACH)
            continue;
        return errno == EAGAIN || errno == EWOULDBLOCK ? LAN_HOST_WOULD_BLOCK : LAN_HOST_FAILED;
    }
}

int lan_host_interfaces(lan_host_interface *out, int capacity)
{
    int count = 0;
#ifdef __SWITCH__
    u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
    if (capacity > 0 && R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2)) && ip) {
            out[0].address = ntohl(ip);
            out[0].netmask = mask ? ntohl(mask) : 0xffffff00u;
            out[0].broadcast = out[0].address | ~out[0].netmask;
            count = 1;
        }
        nifmExit();
    }
#else
    struct ifaddrs *list = 0;
    if (getifaddrs(&list) != 0)
        return 0;
    for (const struct ifaddrs *i = list; i && count < capacity; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask || !(i->ifa_flags & IFF_UP) ||
            (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_BROADCAST))
            continue;
        out[count].address = ntohl(((const struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
        out[count].netmask = ntohl(((const struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr);
        out[count].broadcast = out[count].address | ~out[count].netmask;
        count++;
    }
    freeifaddrs(list);
#endif
    return count;
}

int lan_host_default_gateway(unsigned int *gateway)
{
    (void)gateway;  // only to ask the router for a port, which this port does not
    return -1;
}

unsigned long long lan_host_microseconds(void)
{
#ifdef __SWITCH__
    return armTicksToNs(armGetSystemTick()) / 1000;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000ull + (unsigned long long)t.tv_nsec / 1000ull;
#endif
}

void *lan_host_pages_alloc(unsigned int size) { return calloc(1, size); }
void lan_host_pages_free(void *pages, unsigned int size)
{
    (void)size;
    free(pages);
}

int port_host_random(void *buffer, unsigned long size)
{
#ifdef __SWITCH__
    randomGet(buffer, size);
    return 1;
#else
    return getrandom(buffer, size, 0) == (ssize_t)size;
#endif
}

// ---- locks and threads ----

typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t condition;
} monitor;
static monitor g_lan = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER };
static monitor g_live = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER };

static void monitor_wait(monitor *m, unsigned int timeout_ms)
{
    if (timeout_ms == LAN_HOST_FOREVER) {
        pthread_cond_wait(&m->condition, &m->mutex);
        return;
    }
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += timeout_ms / 1000;
    until.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    pthread_cond_timedwait(&m->condition, &m->mutex, &until);
}

typedef struct {
    void (*entry)(void *);
    void *argument;
    const char *name;
} thread_start;

static void *thread_main(void *data)
{
    const thread_start s = *(const thread_start *)data;
    free(data);
    if (g_config.thread_start)
        g_config.thread_start(s.name);
    s.entry(s.argument);
    return 0;
}

static int thread_create(pthread_t *thread, const char *name, void (*entry)(void *), void *argument)
{
    thread_start *s = (thread_start *)malloc(sizeof(*s));
    if (!s)
        return -1;
    s->entry = entry;
    s->argument = argument;
    s->name = name;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 512 * 1024);  // the requests' buffers are on the stack
    const int error = pthread_create(thread, &attributes, thread_main, s);
    pthread_attr_destroy(&attributes);
    if (error)
        free(s);
    return error ? -1 : 0;
}

static pthread_t g_lan_thread;

void lan_host_lock(void) { pthread_mutex_lock(&g_lan.mutex); }
void lan_host_unlock(void) { pthread_mutex_unlock(&g_lan.mutex); }
void lan_host_wait(unsigned int timeout_ms) { monitor_wait(&g_lan, timeout_ms); }
void lan_host_wake_all(void) { pthread_cond_broadcast(&g_lan.condition); }
int lan_host_thread_start(void (*entry)(void *), void *argument)
{
    return thread_create(&g_lan_thread, "online datagrams", entry, argument);
}
void lan_host_thread_join(void) { pthread_join(g_lan_thread, 0); }

void live_host_lock(void) { pthread_mutex_lock(&g_live.mutex); }
void live_host_unlock(void) { pthread_mutex_unlock(&g_live.mutex); }
void live_host_wait(unsigned int timeout_ms) { monitor_wait(&g_live, timeout_ms); }
void live_host_wake_all(void) { pthread_cond_broadcast(&g_live.condition); }
int live_host_thread_start(void (*entry)(void *), void *argument)
{
    pthread_t thread;
    if (thread_create(&thread, "online requests", entry, argument) != 0)
        return -1;
    pthread_detach(thread);
    return 0;
}
unsigned long live_host_thread_id(void) { return (unsigned long)pthread_self(); }
void live_host_sleep_ms(unsigned int ms) { usleep(ms * 1000u); }

// ---- TCP ----

int live_host_resolve(const char *host, unsigned int *ipv4_out)
{
    struct in_addr literal;
    if (inet_pton(AF_INET, host, &literal) == 1) {
        *ipv4_out = ntohl(literal.s_addr);
        return 0;
    }
    struct addrinfo hints, *list = 0;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    const int error = getaddrinfo(host, 0, &hints, &list);
    if (error != 0 || !list) {
        char line[96];
        snprintf(line, sizeof(line), "live: the server's name was not found (%d, errno %d)", error, errno);
        lan_host_log(line);
        return -1;
    }
    *ipv4_out = ntohl(((const struct sockaddr_in *)list->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(list);
    return 0;
}

int live_host_tcp_set_nonblocking(live_host_socket fd, int yes) { return set_nonblocking((int)fd, yes); }

int live_host_tcp_open(int nonblocking, live_host_socket *out)
{
    *out = LIVE_HOST_NO_SOCKET;
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0)
        return LIVE_HOST_FAILED;
    int on = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    if (nonblocking && set_nonblocking(fd, 1) != 0) {
        close(fd);
        return LIVE_HOST_FAILED;
    }
    *out = fd;
    return LIVE_HOST_OK;
}

int live_host_tcp_connect(live_host_socket fd, unsigned int ipv4, unsigned short port)
{
    const struct sockaddr_in to = socket_address(ipv4, port);
    if (connect((int)fd, (const struct sockaddr *)&to, sizeof(to)) == 0 || errno == EISCONN)
        return LIVE_HOST_OK;
    return errno == EINPROGRESS || errno == EALREADY || errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR
        ? LIVE_HOST_IN_PROGRESS : LIVE_HOST_FAILED;
}

int live_host_tcp_send(live_host_socket fd, const void *data, int size)
{
    for (;;) {
        const ssize_t n = send((int)fd, data, (size_t)size, MSG_NOSIGNAL);
        if (n >= 0)
            return (int)n;
        if (errno != EINTR)
            return errno == EAGAIN || errno == EWOULDBLOCK ? LIVE_HOST_WOULD_BLOCK : LIVE_HOST_FAILED;
    }
}

int live_host_tcp_recv(live_host_socket fd, void *buffer, int size)
{
    for (;;) {
        const ssize_t n = recv((int)fd, buffer, (size_t)size, 0);
        if (n >= 0)
            return (int)n;
        if (errno != EINTR)
            return errno == EAGAIN || errno == EWOULDBLOCK ? LIVE_HOST_WOULD_BLOCK : LIVE_HOST_FAILED;
    }
}

static int socket_error(live_host_socket fd)
{
    int error = 0;
    socklen_t size = sizeof(error);
    return getsockopt((int)fd, SOL_SOCKET, SO_ERROR, &error, &size) != 0 ? errno : error;
}

int live_host_tcp_poll(live_host_socket fd, int *readable, int *writable, int *error)
{
    struct pollfd p = { (int)fd, POLLIN | POLLOUT, 0 };
    if (poll(&p, 1, 0) < 0)
        return errno == EINTR ? LIVE_HOST_OK : LIVE_HOST_FAILED;
    const int failed = (p.revents & (POLLERR | POLLNVAL)) != 0;
    if (readable)
        *readable = (p.revents & (POLLIN | POLLHUP)) != 0;
    if (writable)
        *writable = !failed && (p.revents & POLLOUT) != 0;
    if (error)
        *error = failed;
    return LIVE_HOST_OK;
}

static int wait_for(live_host_socket fd, short events, unsigned int timeout_ms)
{
    struct pollfd p = { (int)fd, events, 0 };
    int ready;
    do
        ready = poll(&p, 1, (int)timeout_ms);
    while (ready < 0 && errno == EINTR);
    return ready > 0;
}

int live_host_tcp_wait_connect(live_host_socket fd, unsigned int timeout_ms)
{
    return wait_for(fd, POLLOUT, timeout_ms) && socket_error(fd) == 0 ? LIVE_HOST_OK : LIVE_HOST_FAILED;
}
int live_host_tcp_wait_readable(live_host_socket fd, unsigned int timeout_ms)
{
    return wait_for(fd, POLLIN, timeout_ms);  // 1 when there is something to read, 0 when the time is over
}
int live_host_tcp_pending(live_host_socket fd, unsigned int *bytes)
{
    int n = 0;
    if (ioctl((int)fd, FIONREAD, &n) != 0)
        return LIVE_HOST_FAILED;
    *bytes = n > 0 ? (unsigned int)n : 0;
    return LIVE_HOST_OK;
}
int live_host_tcp_shutdown(live_host_socket fd, int how)
{
    return shutdown((int)fd, how) == 0 ? LIVE_HOST_OK : LIVE_HOST_FAILED;
}
void live_host_tcp_close(live_host_socket fd)
{
    if (fd != LIVE_HOST_NO_SOCKET)
        close((int)fd);
}

// ---- TLS ----

enum tls_operation { TLS_HANDSHAKE, TLS_READ, TLS_WRITE };

#ifdef __SWITCH__
struct live_host_tls {
    SslContext context;
    SslConnection connection;
    unsigned int timeout_ms;
};

static pthread_once_t g_tls_once = PTHREAD_ONCE_INIT;
static int g_tls_ready;
static void tls_initialize(void) { g_tls_ready = R_SUCCEEDED(sslInitialize(3)); }

#define SSL_WOULD_BLOCK MAKERESULT(123, 204)

static void log_tls(const char *what, Result rc)
{
    char line[96];
    snprintf(line, sizeof(line), "live: TLS, %s: %04u-%04u", what, 2000 + R_MODULE(rc), R_DESCRIPTION(rc));
    lan_host_log(line);
}

static int tls_io(live_host_tls *tls, int operation, void *buffer, int size)
{
    const unsigned long long deadline = lan_host_microseconds() + tls->timeout_ms * 1000ull;
    for (;;) {
        u32 n = 0;
        const Result rc = operation == TLS_HANDSHAKE ? sslConnectionDoHandshake(&tls->connection, 0, 0, 0, 0)
            : operation == TLS_READ                  ? sslConnectionRead(&tls->connection, buffer, (u32)size, &n)
                                                     : sslConnectionWrite(&tls->connection, buffer, (u32)size, &n);
        if (R_SUCCEEDED(rc))
            return operation == TLS_HANDSHAKE ? 1 : (int)n;
        if (rc != SSL_WOULD_BLOCK) {
            log_tls(operation == TLS_HANDSHAKE ? "handshake" : operation == TLS_READ ? "read" : "write", rc);
            if (operation == TLS_HANDSHAKE)
                log_tls("certificate", sslConnectionGetVerifyCertError(&tls->connection));
            return LIVE_HOST_FAILED;
        }
        const unsigned long long now = lan_host_microseconds();
        if (now >= deadline)
            return LIVE_HOST_WOULD_BLOCK;
        u32 events = 0;
        unsigned long long left = (deadline - now + 999) / 1000;
        (void)sslConnectionPoll(&tls->connection, operation == TLS_WRITE ? SslPollEvent_Write : SslPollEvent_Read, &events,
            (u32)(left < 100 ? left : 100));  // a handshake also writes
    }
}

const char *live_host_tls_connect(live_host_socket fd, const char *host, const char *ca_file, unsigned int timeout_ms,
    live_host_tls **out)
{
    (void)ca_file;
    *out = 0;
    pthread_once(&g_tls_once, tls_initialize);
    if (!g_tls_ready)
        return "live: the console's TLS service cannot be opened";
    live_host_tls *tls = (live_host_tls *)calloc(1, sizeof(*tls));
    if (!tls)
        return "live: out of memory";
    tls->timeout_ms = timeout_ms;
    if (R_FAILED(sslCreateContext(&tls->context, SslVersion_Auto))) {
        free(tls);
        return "live: the console's TLS service gives no context";
    }
    const Result roots = sslContextImportServerPki(&tls->context, g_config.roots, g_config.roots_size, SslCertificateFormat_Pem, 0);
    if (R_FAILED(roots))
        log_tls("our certificate roots", roots);  // the console's own may still do
    if (R_FAILED(sslContextCreateConnection(&tls->context, &tls->connection))) {
        sslContextClose(&tls->context);
        free(tls);
        return "live: the console's TLS service gives no connection";
    }
    sslConnectionSetOption(&tls->connection, SslOptionType_DoNotCloseSocket, true);
    // The peer, the name and the date are verified unless told otherwise.
    const int set = (socketSslConnectionSetSocketDescriptor(&tls->connection, (int)fd) >= 0 || errno == ENOENT) &&
        R_SUCCEEDED(sslConnectionSetHostName(&tls->connection, host, (u32)strlen(host))) &&
        R_SUCCEEDED(sslConnectionSetIoMode(&tls->connection, SslIoMode_NonBlocking));
    if (!set || tls_io(tls, TLS_HANDSHAKE, 0, 0) != 1) {
        live_host_tls_close(tls);
        return "live: the secure connection to the server failed";
    }
    *out = tls;
    return 0;
}

int live_host_tls_pending(live_host_tls *tls)
{
    s32 n = 0;
    return R_SUCCEEDED(sslConnectionPending(&tls->connection, &n)) && n > 0;
}

void live_host_tls_close(live_host_tls *tls)
{
    sslConnectionClose(&tls->connection);
    sslContextClose(&tls->context);
    free(tls);
}
#else
struct live_host_tls {
    SSL *ssl;
    live_host_socket fd;
    unsigned int timeout_ms;
};

static int tls_io(live_host_tls *tls, int operation, void *buffer, int size)
{
    const unsigned long long deadline = lan_host_microseconds() + tls->timeout_ms * 1000ull;
    for (;;) {
        ERR_clear_error();
        const int n = operation == TLS_HANDSHAKE ? SSL_connect(tls->ssl)
            : operation == TLS_READ              ? SSL_read(tls->ssl, buffer, size)
                                                 : SSL_write(tls->ssl, buffer, size);
        if (n > 0)
            return n;
        const int error = SSL_get_error(tls->ssl, n);
        if (error == SSL_ERROR_ZERO_RETURN)
            return 0;
        if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE)
            return LIVE_HOST_FAILED;
        const unsigned long long now = lan_host_microseconds();
        if (now >= deadline ||
            !wait_for(tls->fd, error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, (unsigned int)((deadline - now + 999) / 1000)))
            return LIVE_HOST_WOULD_BLOCK;
    }
}

const char *live_host_tls_connect(live_host_socket fd, const char *host, const char *ca_file, unsigned int timeout_ms,
    live_host_tls **out)
{
    (void)ca_file;
    *out = 0;
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    SSL_CTX_set_verify(context, SSL_VERIFY_PEER, 0);
    BIO *pem = BIO_new_mem_buf(g_config.roots, (int)g_config.roots_size);
    for (X509 *root; (root = PEM_read_bio_X509(pem, 0, 0, 0));) {
        X509_STORE_add_cert(SSL_CTX_get_cert_store(context), root);
        X509_free(root);
    }
    BIO_free(pem);
    live_host_tls *tls = (live_host_tls *)calloc(1, sizeof(*tls));
    tls->ssl = SSL_new(context);
    SSL_CTX_free(context);
    tls->fd = fd;
    tls->timeout_ms = timeout_ms;
    struct in_addr ip;
    if (inet_pton(AF_INET, host, &ip) == 1) {
        X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(tls->ssl), host);
    } else {
        SSL_set_tlsext_host_name(tls->ssl, host);
        SSL_set1_host(tls->ssl, host);
    }
    SSL_set_fd(tls->ssl, (int)fd);
    if (tls_io(tls, TLS_HANDSHAKE, 0, 0) != 1) {
        live_host_tls_close(tls);
        return "live: the secure connection to the server failed";
    }
    *out = tls;
    return 0;
}

int live_host_tls_pending(live_host_tls *tls) { return SSL_has_pending(tls->ssl); }
void live_host_tls_close(live_host_tls *tls)
{
    SSL_free(tls->ssl);
    free(tls);
}
#endif

int live_host_tls_send(live_host_tls *tls, const void *data, int size) { return tls_io(tls, TLS_WRITE, (void *)data, size); }
int live_host_tls_recv(live_host_tls *tls, void *buffer, int size) { return tls_io(tls, TLS_READ, buffer, size); }

// ---- files ----

int live_host_read_file(const char *path, char *buffer, unsigned int capacity)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    const size_t n = fread(buffer, 1, capacity, f);
    const int bad = ferror(f);
    fclose(f);
    return bad ? -1 : (int)n;
}

// Written aside first, so that a power cut leaves the old file or the new one: it holds the account's only key.
int live_host_write_file(const char *path, const char *data, unsigned int size)
{
    char aside[1100];
    if (snprintf(aside, sizeof(aside), "%s.tmp", path) >= (int)sizeof(aside))
        return -1;
    FILE *f = fopen(aside, "wb");
    if (!f)
        return -1;
    int good = fwrite(data, 1, size, f) == size && fflush(f) == 0 && fsync(fileno(f)) == 0;
    good = fclose(f) == 0 && good;
    if (good && rename(aside, path) != 0) {  // the SD card's file system does not replace a file
        remove(path);
        good = rename(aside, path) == 0;
    }
    return good ? (int)size : -1;
}

int live_host_make_directory(const char *path)
{
    struct stat s;
    return mkdir(path, 0700) == 0 || (stat(path, &s) == 0 && S_ISDIR(s.st_mode)) ? 0 : -1;
}
int live_host_remove_file(const char *path) { return remove(path) == 0 ? 0 : -1; }

static int data_path(const char *name, char path[1024])
{
    return g_config.data && snprintf(path, 1024, "%s/%s", g_config.data, name) < 1024;
}

enum { WIN32_FILE_NOT_FOUND = 2, WIN32_WRITE_FAULT = 29 };

unsigned int port_storage_data_read(const char *name, void *buffer, unsigned int capacity, unsigned int *size)
{
    char path[1024];
    const int n = data_path(name, path) ? live_host_read_file(path, (char *)buffer, capacity) : -1;
    *size = n > 0 ? (unsigned int)n : 0;
    return n < 0 ? WIN32_FILE_NOT_FOUND : 0;
}
unsigned int port_storage_data_write(const char *name, const void *data, unsigned int size)
{
    char path[1024];
    return data_path(name, path) && live_host_write_file(path, (const char *)data, size) == (int)size ? 0 : WIN32_WRITE_FAULT;
}
unsigned int port_storage_data_remove(const char *name)
{
    char path[1024];
    return data_path(name, path) && remove(path) == 0 ? 0 : WIN32_FILE_NOT_FOUND;
}
unsigned int port_storage_data_set_aside(const char *name)
{
    char path[1024], aside[1040];
    if (!data_path(name, path))
        return WIN32_FILE_NOT_FOUND;
    snprintf(aside, sizeof(aside), "%s.corrupt", path);
    remove(aside);
    return rename(path, aside) == 0 ? 0 : WIN32_FILE_NOT_FOUND;
}
unsigned int port_storage_data_lock(const char *name)
{
    (void)name;  // one game at a time has the folder
    return 0;
}

// ---- the console's player ----

int port_profile_user(unsigned long user_index, port_profile_user_info *info)
{
    memset(info, 0, sizeof(*info));
    if (user_index != 0 || !g_config.name || !g_config.name[0])
        return 0;
    info->kind = PORT_SIGNIN_PROFILE;
    info->xuid = PORT_PROFILE_OFFLINE_XUID;
    info->serial = 1;
    snprintf(info->name, sizeof(info->name), "%s", g_config.name);  // each name has an account of its own
    return 1;
}
void port_profile_guest_name(const char *sponsor, unsigned long number, char name[PORT_PROFILE_GAMERTAG_MAX + 1])
{
    snprintf(name, PORT_PROFILE_GAMERTAG_MAX + 1, "%.11s (%lu)", sponsor, number);
}
int guide_toast_post(int kind, const char *title, const char *text, const char *detail, const char *hint)
{
    (void)kind;
    (void)detail;
    (void)hint;
    if (g_config.notice)
        g_config.notice(title, text);
    return 1;
}

// ---- what this port does not have ----

void port_achievements_sync(unsigned int user_index) { (void)user_index; }
int port_invite_current_lobby(port_invite_lobby *lobby, const char **why)
{
    (void)lobby;
    if (why)
        *why = "";
    return 0;
}
int port_invite_received(const port_invite *invite)
{
    (void)invite;
    return 0;
}
void port_portmap_request(unsigned short port) { (void)port; }  // opening the player's router is theirs to decide
int port_portmap_status(unsigned int *ip, unsigned short *port)
{
    (void)ip;
    (void)port;
    return 0;
}
