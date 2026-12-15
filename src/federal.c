#include "comum.h"
#include <inttypes.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    uint64_t key, id, nonce;
    int pedido, origem, destino, mes;
    char servico[40];
    int status;
    bool ack;
} Evento;
/* status: 0 reservado, 1 realizado, 2 expirado. */
static Evento eventos[MAX_EVENTS];
static int total, mes = 1, calendario;
static int cota[N], usados[N], reservados[N], debito[N];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int mes_real(void) {
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    return (tm.tm_year + 1900) * 12 + tm.tm_mon;
}
static void virar(void) {
    for (int i = 0; i < N; i++) {
        int desconto = debito[i] > LIMIT ? LIMIT : debito[i];
        cota[i] = LIMIT - desconto;
        debito[i] -= desconto;
        usados[i] = reservados[i] = 0;
    }
    for (int j = 0; j < total; j++)
        if (eventos[j].status == 0)
            eventos[j].status = 2;
    mes++;
}
static void atualizar(void) {
    int agora = mes_real();
    while (calendario < agora) {
        virar();
        calendario++;
    }
}
static Evento *por_chave(uint64_t key) {
    for (int j = 0; j < total; j++)
        if (eventos[j].key == key)
            return &eventos[j];
    return NULL;
}
static void resposta_evento(Evento *e, char *r) {
    if (e->status == 2) {
        snprintf(r, MSG, "ERRO chave_expirada");
        return;
    }
    if (e->status == 1) {
        snprintf(r, MSG, "OK chave=%" PRIu64 " destino=%d/%d mes=%d", e->key, estados[e->destino],
                 municipios[e->destino], e->mes);
        return;
    }
    snprintf(r, MSG, "ENCAMINHAR chave=%" PRIu64 " destino=%d/%d local=%s", e->key,
             estados[e->destino], municipios[e->destino], nomes[e->destino]);
}
static void realizar(Evento *e) {
    e->status = 1;
    reservados[e->destino]--;
    usados[e->destino]++;
    if (e->origem != e->destino)
        debito[e->origem]++;
    else
        e->ack = true;
}
static bool verificar(uint64_t id) {
    int o = cidade_id(id);
    if (o < 0)
        return false;
    char q[MSG], r[MSG];
    snprintf(q, sizeof q, "VERIFY %" PRIu64, id);
    return !tcp_call(host_estado(estados[o]), porta_estado(estados[o]), q, r) && !strcmp(r, "OK");
}
static int pending_state(int e, char *r) {
    char a[MSG];
    int rc = tcp_call(host_estado(e), porta_estado(e), "PENDING", a);
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < total; i++)
        if (eventos[i].status == 1 && !eventos[i].ack && estados[eventos[i].origem] == e)
            n++;
    pthread_mutex_unlock(&mu);
    snprintf(r, MSG, "PENDENCIAS estado=%d federal=%d estado_resposta=%.200s", e, n,
             rc ? "INDISPONIVEL" : a);
    return n;
}
static void tratar(char *q, char *r, bool admin) {
    char *v[8];
    int n = campos(q, v, 8);
    uint64_t id = 0, c = 0, key = 0, nonce = 0;
    strcpy(r, "ERRO comando_invalido");
    if (n < 1)
        return;
    if (n == 2 && !strcmp(v[0], "PENDING") && numero(v[1], &c) && c >= 1 && c <= 2) {
        pending_state((int)c, r);
        return;
    }
    bool req = n == 5 && (!strcmp(v[0], "LOCAL") || !strcmp(v[0], "SEARCH")) && numero(v[1], &id) &&
               numero(v[2], &c) && c < N && servico_valido(v[3]) && numero(v[4], &nonce) &&
               nonce > 0;
    bool use = n == 5 && !strcmp(v[0], "USE") && numero(v[1], &id) && numero(v[2], &c) && c < N &&
               servico_valido(v[3]) && numero(v[4], &key);
    if (req && ((!strcmp(v[0], "LOCAL")) != (!strcmp(servicos[c], v[3])))) {
        strcpy(r, "ERRO catalogo_inconsistente");
        return;
    }
    if (req && !verificar(id)) {
        strcpy(r, "ERRO usuario_nao_validado");
        return;
    }
    pthread_mutex_lock(&mu);
    atualizar();
    if (req) {
        Evento *e = NULL;
        for (int j = 0; j < total; j++)
            if (eventos[j].id == id && eventos[j].nonce == nonce) {
                e = &eventos[j];
                break;
            }
        if (e) {
            if (e->pedido != (int)c || strcmp(e->servico, v[3]))
                strcpy(r, "ERRO nonce_em_uso");
            else
                resposta_evento(e, r);
        } else if (total == MAX_EVENTS)
            strcpy(r, "ERRO historico_cheio");
        else {
            bool ok[N];
            for (int j = 0; j < N; j++)
                ok[j] = !strcmp(servicos[j], v[3]) && usados[j] + reservados[j] < cota[j];
            int d = selecionar_destino((int)c, ok);
            if (d < 0)
                strcpy(r, "ERRO sem_servico_disponivel");
            else {
                e = &eventos[total];
                *e = (Evento){.key = (uint64_t)total + 1,
                              .id = id,
                              .nonce = nonce,
                              .pedido = (int)c,
                              .origem = cidade_id(id),
                              .destino = d,
                              .mes = mes};
                total++;
                strcpy(e->servico, v[3]);
                reservados[d]++;
                if (d == (int)c)
                    realizar(e);
                resposta_evento(e, r);
            }
        }
    } else if (use) {
        Evento *e = por_chave(key);
        if (!e || e->id != id || e->destino != (int)c || strcmp(e->servico, v[3]))
            strcpy(r, "ERRO chave_invalida");
        else {
            if (e->status == 0)
                realizar(e);
            resposta_evento(e, r);
        }
    } else if (n == 3 && !strcmp(v[0], "ACK") && numero(v[1], &key) && numero(v[2], &c) && c < N) {
        Evento *e = por_chave(key);
        if (e && e->status == 1 && e->origem == (int)c) {
            e->ack = true;
            strcpy(r, "OK");
        } else
            strcpy(r, "ERRO aviso_invalido");
    } else if (n == 1 && !strcmp(v[0], "ROLLOVER") && admin) {
        virar();
        snprintf(r, MSG, "OK mes=%d", mes);
    } else if (n == 2 && !strcmp(v[0], "STATUS") && numero(v[1], &c) && c < N)
        snprintf(r, MSG, "STATUS cidade=%d/%d mes=%d cota=%d usados=%d reservados=%d debito=%d",
                 estados[c], municipios[c], mes, cota[c], usados[c], reservados[c], debito[c]);
    pthread_mutex_unlock(&mu);
}
static void *cliente(void *p) {
    int fd = *(int *)p;
    free(p);
    char q[MSG], r[MSG];
    struct sockaddr_in a;
    socklen_t len = sizeof a;
    bool admin = !getpeername(fd, (void *)&a, &len) && ntohl(a.sin_addr.s_addr) == INADDR_LOOPBACK;
    if (!ler_linha(fd, q, sizeof q)) {
        tratar(q, r, admin);
        enviar_linha(fd, r);
    }
    close(fd);
    return NULL;
}
static void *notificar(void *unused) {
    (void)unused;
    while (1) {
        pthread_mutex_lock(&mu);
        atualizar();
        int n = total;
        pthread_mutex_unlock(&mu);
        for (int j = 0; j < n; j++) {
            pthread_mutex_lock(&mu);
            Evento e = eventos[j];
            pthread_mutex_unlock(&mu);
            if (e.status != 1 || e.ack)
                continue;
            char q[MSG], r[MSG];
            snprintf(q, sizeof q, "DELIVER %" PRIu64 " %" PRIu64 " %d %d %s", e.key, e.id, e.origem,
                     e.destino, e.servico);
            tcp_call(host_estado(estados[e.origem]), porta_estado(estados[e.origem]), q, r);
        }
        for (int s = 1; s <= 2; s++) {
            char r[MSG];
            pending_state(s, r);
            printf("%s\n", r);
        }
        sleep(1);
    }
    return NULL;
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1) {
        char q[MSG] = "", r[MSG];
        size_t used = 0;
        for (int i = 1; i < argc; i++) {
            int n = snprintf(q + used, sizeof q - used, "%s%s", i > 1 ? " " : "", argv[i]);
            if (n < 0 || (size_t)n >= sizeof q - used)
                return 2;
            used += (size_t)n;
        }
        if (tcp_call(host_federal(), porta_federal(), q, r))
            falha("federal");
        puts(r);
        return strncmp(r, "ERRO", 4) == 0;
    }
    calendario = mes_real();
    for (int i = 0; i < N; i++)
        cota[i] = LIMIT;
    int fd = tcp_listen(porta_federal());
    if (fd < 0)
        falha("listen federal");
    pthread_t t;
    if (pthread_create(&t, NULL, notificar, NULL))
        return 1;
    pthread_detach(t);
    printf("Federal TCP porta=%d\n", porta_federal());
    while (1) {
        int c = accept(fd, NULL, NULL);
        if (c < 0)
            continue;
        int *p = malloc(sizeof *p);
        if (!p) {
            close(c);
            continue;
        }
        *p = c;
        if (pthread_create(&t, NULL, cliente, p)) {
            free(p);
            close(c);
        } else
            pthread_detach(t);
    }
}
