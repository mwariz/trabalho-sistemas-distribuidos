#include "comum.h"
#include <inttypes.h>
#include <pthread.h>
#include <rpc/rpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    char cpf[12];
    uint64_t id;
} Usuario;
typedef struct {
    uint64_t key, id;
    int origem, destino;
    char servico[40];
    bool ack;
} Aviso;
static Usuario users[MAX_EVENTS];
static Aviso avisos[MAX_EVENTS];
static int nu, na, estado;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static bool pertence(uint64_t c) {
    return c < N && estados[c] == estado;
}
static bool cpf_valido(const char *s) {
    uint64_t x;
    return strlen(s) == 11 && numero(s, &x);
}
static void controle(char *q, char *r) {
    char *v[7];
    int n = campos(q, v, 7);
    uint64_t id, key, o, d;
    strcpy(r, "ERRO comando_invalido");
    pthread_mutex_lock(&mu);
    if (n == 2 && !strcmp(v[0], "VERIFY") && numero(v[1], &id)) {
        strcpy(r, "ERRO desconhecido");
        for (int i = 0; i < nu; i++)
            if (users[i].id == id) {
                strcpy(r, "OK");
                break;
            }
    } else if (n == 1 && !strcmp(v[0], "PENDING")) {
        int count = 0;
        for (int i = 0; i < na; i++)
            if (!avisos[i].ack)
                count++;
        snprintf(r, MSG, "%d", count);
    } else if (n == 6 && !strcmp(v[0], "DELIVER") && numero(v[1], &key) && numero(v[2], &id) &&
               numero(v[3], &o) && pertence(o) && numero(v[4], &d) && d < N &&
               servico_valido(v[5]) && cidade_id(id) == (int)o) {
        int j = 0;
        while (j < na && avisos[j].key != key)
            j++;
        if (j < na)
            strcpy(r, "OK");
        else if (na == MAX_EVENTS)
            strcpy(r, "ERRO fila_cheia");
        else {
            Aviso *a = &avisos[na++];
            *a = (Aviso){.key = key, .id = id, .origem = (int)o, .destino = (int)d};
            strcpy(a->servico, v[5]);
            strcpy(r, "OK");
            printf("NOTIFICACAO_ESTADO estado=%d chave=%" PRIu64 "\n", estado, key);
        }
    }
    pthread_mutex_unlock(&mu);
}
static void *tcp_controle(void *p) {
    int fd = *(int *)p;
    while (1) {
        int c = accept(fd, NULL, NULL);
        if (c < 0)
            continue;
        char q[MSG], r[MSG];
        if (!ler_linha(c, q, sizeof q)) {
            controle(q, r);
            enviar_linha(c, r);
        }
        close(c);
    }
    return NULL;
}
static void tratar_rpc(const char *in, char *r) {
    char q[MSG], original[MSG], *v[8];
    strcpy(r, "ERRO comando_invalido");
    if (strlen(in) >= sizeof q)
        return;
    strcpy(q, in);
    strcpy(original, in);
    int n = campos(q, v, 8);
    uint64_t c, id, k;
    if (n == 3 && !strcmp(v[0], "REGISTER") && numero(v[1], &c) && pertence(c) &&
        cpf_valido(v[2])) {
        pthread_mutex_lock(&mu);
        int j = 0;
        while (j < nu && strcmp(users[j].cpf, v[2]))
            j++;
        if (j < nu) {
            if (cidade_id(users[j].id) != (int)c)
                strcpy(r, "ERRO cpf_ja_cadastrado_em_outro_municipio");
            else
                snprintf(r, MSG, "OK id=%" PRIu64, users[j].id);
        } else if (nu == MAX_EVENTS)
            strcpy(r, "ERRO cadastro_cheio");
        else {
            Usuario *u = &users[nu];
            u->id = gerar_id((uint64_t)nu + 1, (unsigned)estado, (unsigned)municipios[c]);
            strcpy(u->cpf, v[2]);
            nu++;
            snprintf(r, MSG, "OK id=%" PRIu64, u->id);
        }
        pthread_mutex_unlock(&mu);
        return;
    }
    if (n == 2 && !strcmp(v[0], "NOTICE") && numero(v[1], &c) && pertence(c)) {
        pthread_mutex_lock(&mu);
        strcpy(r, "VAZIO");
        for (int j = 0; j < na; j++)
            if (!avisos[j].ack && avisos[j].origem == (int)c) {
                Aviso *a = &avisos[j];
                snprintf(r, MSG, "AVISO %" PRIu64 " %" PRIu64 " %d/%d %s", a->key, a->id,
                         estados[a->destino], municipios[a->destino], a->servico);
                break;
            }
        pthread_mutex_unlock(&mu);
        return;
    }
    if (n == 3 && !strcmp(v[0], "ACK") && numero(v[1], &k) && numero(v[2], &c) && pertence(c)) {
        bool found = false;
        pthread_mutex_lock(&mu);
        for (int j = 0; j < na; j++)
            if (avisos[j].key == k && avisos[j].origem == (int)c) {
                found = true;
                break;
            }
        pthread_mutex_unlock(&mu);
        if (!found)
            return;
        if (tcp_call(host_federal(), porta_federal(), original, r)) {
            strcpy(r, "ERRO federal_indisponivel");
            return;
        }
        if (!strcmp(r, "OK")) {
            pthread_mutex_lock(&mu);
            for (int j = 0; j < na; j++)
                if (avisos[j].key == k)
                    avisos[j].ack = true;
            pthread_mutex_unlock(&mu);
        }
        return;
    }
    bool atendimento =
        n == 5 && (!strcmp(v[0], "LOCAL") || !strcmp(v[0], "SEARCH") || !strcmp(v[0], "USE")) &&
        numero(v[1], &id) && numero(v[2], &c) && pertence(c) && servico_valido(v[3]) &&
        numero(v[4], &k);
    bool status = n == 2 && !strcmp(v[0], "STATUS") && numero(v[1], &c) && pertence(c);
    if (atendimento || status) {
        if (tcp_call(host_federal(), porta_federal(), original, r))
            strcpy(r, "ERRO federal_indisponivel_repetir_mesma_operacao");
    }
}
static bool_t xdr_mensagem(XDR *x, char **s) {
    return xdr_string(x, s, MSG - 1);
}
static bool_t xdr_nada(XDR *x, void *p) {
    (void)x;
    (void)p;
    return TRUE;
}
static void dispatch(struct svc_req *rq, SVCXPRT *x) {
    if (rq->rq_proc == NULLPROC) {
        svc_sendreply(x, (xdrproc_t)xdr_nada, NULL);
        return;
    }
    if (rq->rq_proc != RPC_CALL) {
        svcerr_noproc(x);
        return;
    }
    char *arg = NULL;
    if (!svc_getargs(x, (xdrproc_t)xdr_mensagem, (caddr_t)&arg)) {
        svcerr_decode(x);
        return;
    }
    char out[MSG], *p = out;
    tratar_rpc(arg, out);
    if (!svc_sendreply(x, (xdrproc_t)xdr_mensagem, (caddr_t)&p))
        svcerr_systemerr(x);
    svc_freeargs(x, (xdrproc_t)xdr_mensagem, (caddr_t)&arg);
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    uint64_t e;
    if (argc != 2 || !numero(argv[1], &e) || e < 1 || e > 2) {
        fprintf(stderr, "uso: estado 1|2\n");
        return 2;
    }
    estado = (int)e;
    int control = tcp_listen(porta_estado(estado));
    if (control < 0)
        falha("TCP estado");
    pthread_t t;
    if (pthread_create(&t, NULL, tcp_controle, &control))
        return 1;
    pthread_detach(t);
    int fd = tcp_listen(porta_rpc(estado));
    if (fd < 0)
        falha("RPC estado");
    SVCXPRT *x = svctcp_create(fd, 0, 0);
    if (!x || !svc_register(x, RPC_PROG, RPC_VERS, dispatch, 0)) {
        fprintf(stderr, "falha RPC\n");
        return 1;
    }
    printf("Estado %d TCP=%d RPC=%d\n", estado, porta_estado(estado), porta_rpc(estado));
    svc_run();
    return 1;
}
