#include "comum.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <rpc/rpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

const int estados[N] = {1, 1, 1, 2, 2, 2};
const int municipios[N] = {11, 12, 13, 21, 22, 23};
const char *nomes[N] = {"Aparecida", "Goiania", "Anapolis", "Brasilia", "Taguatinga", "Gama"};
const char *servicos[N] = {"consulta:clinica", "vacina:gripe", "consulta:cardiologia",
                           "vacina:hepatite",  "vacina:gripe", "consulta:clinica"};
uint64_t gerar_id(uint64_t p, unsigned e, unsigned m) {
    if (!p || p >= (UINT64_C(1) << 43) || e > 31 || m > 65535)
        return 0;
    return (p << 21) | ((uint64_t)e << 16) | m;
}
unsigned id_estado(uint64_t id) {
    return (unsigned)((id >> 16) & 31);
}
unsigned id_municipio(uint64_t id) {
    return (unsigned)(id & 65535);
}
int cidade_indice(unsigned e, unsigned m) {
    for (int i = 0; i < N; i++)
        if ((unsigned)estados[i] == e && (unsigned)municipios[i] == m)
            return i;
    return -1;
}
int cidade_id(uint64_t id) {
    return cidade_indice(id_estado(id), id_municipio(id));
}
/* Prioridade: solicitante, mesmo estado, demais estados; ordem do cadastro. */
int selecionar_destino(int solicitante, const bool elegivel[N]) {
    if (solicitante < 0 || solicitante >= N)
        return -1;
    if (elegivel[solicitante])
        return solicitante;
    for (int i = 0; i < N; i++)
        if (elegivel[i] && estados[i] == estados[solicitante])
            return i;
    for (int i = 0; i < N; i++)
        if (elegivel[i])
            return i;
    return -1;
}
bool servico_valido(const char *s) {
    for (int i = 0; i < N; i++)
        if (!strcmp(s, servicos[i]))
            return true;
    return false;
}
bool numero(const char *s, uint64_t *v) {
    if (!s || !*s)
        return false;
    for (const char *p = s; *p; p++)
        if (*p < '0' || *p > '9')
            return false;
    errno = 0;
    char *end;
    unsigned long long x = strtoull(s, &end, 10);
    if (errno || *end)
        return false;
    *v = x;
    return true;
}
static int base(void) {
    const char *s = getenv("SD_PORTA_BASE");
    uint64_t v;
    return s && numero(s, &v) && v >= 1024 && v <= 65000 ? (int)v : 7000;
}
const char *host_estado(int e) {
    const char *s = getenv(e == 1 ? "SD_ESTADO1_HOST" : "SD_ESTADO2_HOST");
    return s ? s : "127.0.0.1";
}
const char *host_federal(void) {
    const char *s = getenv("SD_FEDERAL_HOST");
    return s ? s : "127.0.0.1";
}
int porta_federal(void) {
    return base();
}
int porta_estado(int e) {
    return base() + e;
}
int porta_rpc(int e) {
    return base() + 10 + e;
}
void caminho_ipc(int c, char *out, size_t n) {
    const char *s = getenv("SD_IPC_DIR");
    snprintf(out, n, "%s/rotas-%d-%d.sock", s ? s : "/tmp", estados[c], municipios[c]);
}
void falha(const char *s) {
    perror(s);
    exit(EXIT_FAILURE);
}
static void timeout(int fd) {
    struct timeval t = {3, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
}
int tcp_listen(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
    if (fd < 0)
        return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    struct sockaddr_in a = {.sin_family = AF_INET,
                            .sin_port = htons((uint16_t)port),
                            .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(fd, (void *)&a, sizeof a) || listen(fd, 64)) {
        close(fd);
        return -1;
    }
    return fd;
}
int unix_listen(const char *path) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof a.sun_path) {
        close(fd);
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(a.sun_path, path);
    if (bind(fd, (void *)&a, sizeof a) || listen(fd, 64)) {
        close(fd);
        return -1;
    }
    return fd;
}
int ler_linha(int fd, char *out, size_t n) {
    size_t k = 0;
    timeout(fd);
    while (k + 1 < n) {
        char c;
        ssize_t r = recv(fd, &c, 1, 0);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0 || c == '\0')
            return -1;
        if (c == '\n') {
            out[k] = 0;
            return 0;
        }
        out[k++] = c;
    }
    return -1;
}
int enviar_linha(int fd, const char *s) {
    char buf[MSG + 1];
    int n = snprintf(buf, sizeof buf, "%s\n", s);
    if (n < 0 || n >= (int)sizeof buf)
        return -1;
    timeout(fd);
    size_t off = 0;
    while (off < (size_t)n) {
        ssize_t r = send(fd, buf + off, (size_t)n - off, MSG_NOSIGNAL);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return -1;
        off += (size_t)r;
    }
    return 0;
}
static int exchange(int fd, const char *req, char *res) {
    int r = enviar_linha(fd, req);
    if (!r)
        r = ler_linha(fd, res, MSG);
    close(fd);
    return r;
}
int tcp_call(const char *host, int port, const char *req, char *res) {
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *a = NULL;
    char p[16];
    snprintf(p, sizeof p, "%d", port);
    if (getaddrinfo(host, p, &hints, &a))
        return -1;
    int fd = -1;
    for (struct addrinfo *v = a; v; v = v->ai_next) {
        fd = socket(v->ai_family, v->ai_socktype, v->ai_protocol);
        if (fd < 0)
            continue;
        timeout(fd);
        if (!connect(fd, v->ai_addr, v->ai_addrlen))
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(a);
    return fd < 0 ? -1 : exchange(fd, req, res);
}
int unix_call(const char *path, const char *req, char *res) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof a.sun_path) {
        close(fd);
        return -1;
    }
    strcpy(a.sun_path, path);
    if (connect(fd, (void *)&a, sizeof a)) {
        close(fd);
        return -1;
    }
    return exchange(fd, req, res);
}
static bool_t xdr_mensagem(XDR *x, char **s) {
    return xdr_string(x, s, MSG - 1);
}
int rpc_call_estado(int e, const char *req, char *res) {
    struct addrinfo h = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *a = NULL;
    if (getaddrinfo(host_estado(e), NULL, &h, &a))
        return -1;
    struct sockaddr_in addr = *(struct sockaddr_in *)a->ai_addr;
    freeaddrinfo(a);
    addr.sin_port = htons((uint16_t)porta_rpc(e));
    int fd = RPC_ANYSOCK;
    CLIENT *c = clnttcp_create(&addr, RPC_PROG, RPC_VERS, &fd, 0, 0);
    if (!c)
        return -1;
    char *in = (char *)req, *out = NULL;
    struct timeval t = {5, 0};
    enum clnt_stat st = clnt_call(c, RPC_CALL, (xdrproc_t)xdr_mensagem, (caddr_t)&in,
                                  (xdrproc_t)xdr_mensagem, (caddr_t)&out, t);
    int r = -1;
    if (st == RPC_SUCCESS && out && strlen(out) < MSG) {
        strcpy(res, out);
        r = 0;
    }
    xdr_free((xdrproc_t)xdr_mensagem, (char *)&out);
    clnt_destroy(c);
    return r;
}
int campos(char *s, char *v[], int max) {
    int n = 0;
    char *save = NULL;
    for (char *p = strtok_r(s, " \t\r", &save); p; p = strtok_r(NULL, " \t\r", &save)) {
        if (n == max)
            return -1;
        v[n++] = p;
    }
    return n;
}
