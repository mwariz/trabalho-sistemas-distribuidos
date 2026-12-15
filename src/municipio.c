
#include "comum.h"
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int cidade;

// Consulta avisos do servidor estadual
static void *avisos(void *p) {
    char q[MSG], r[MSG];
    uint64_t k;

    while (1) {
        snprintf(q, MSG, "NOTICE %d", cidade);

        if (!rpc_call_estado(estados[cidade], q, r) &&
            sscanf(r, "AVISO %" SCNu64, &k) == 1) {

            printf("AVISO_ORIGEM %s\n", r);

            snprintf(q, MSG, "ACK %" PRIu64 " %d", k, cidade);
            rpc_call_estado(estados[cidade], q, r);
        }

        sleep(1);
    }

    return NULL;
}

// Trata os comandos do usuario
static void tratar(char *q, char *r) {
    char *v[6], s[MSG];
    int n = campos(q, v, 6);

    if (n == 2 && !strcmp(v[0], "REGISTER")) {
        snprintf(s, MSG, "REGISTER %d %s", cidade, v[1]);

    } else if (n == 4 && !strcmp(v[0], "REQUEST")) {
        const char *op;

        if (!strcmp(servicos[cidade], v[2]))
            op = "LOCAL";
        else
            op = "SEARCH";

        snprintf(s, MSG, "%s %s %d %s %s",
                 op, v[1], cidade, v[2], v[3]);

    } else if (n == 4 && !strcmp(v[0], "USE")) {
        snprintf(s, MSG, "USE %s %d %s %s",
                 v[1], cidade, v[2], v[3]);

    } else if (n == 1 && !strcmp(v[0], "STATUS")) {
        snprintf(s, MSG, "STATUS %d", cidade);

    } else {
        strcpy(r, "ERRO comando_invalido");
        return;
    }

    if (rpc_call_estado(estados[cidade], s, r))
        strcpy(r, "ERRO estado_indisponivel_repetir_mesma_operacao");
}

// Atende um cliente
static void *cliente(void *p) {
    int fd = *(int *)p;
    free(p);

    char q[MSG], r[MSG];

    if (!ler_linha(fd, q, MSG)) {
        tratar(q, r);
        enviar_linha(fd, r);
    }

    close(fd);
    return NULL;
}

// Cria uma thread independente
static int iniciar_thread(void *(*funcao)(void *), void *arg) {
    pthread_t t;

    if (pthread_create(&t, NULL, funcao, arg))
        return -1;

    pthread_detach(t);
    return 0;
}

int main(int argc, char **argv) {
    uint64_t e, m;
    char path[108];

    setvbuf(stdout, NULL, _IOLBF, 0);

    if (argc != 3) {
        printf("uso: municipio ESTADO MUNICIPIO\n");
        return 1;
    }

    if (!numero(argv[1], &e) || e > 31 ||
        !numero(argv[2], &m) || m > 65535) {
        printf("Estado ou municipio invalido\n");
        return 1;
    }

    cidade = cidade_indice(e, m);

    if (cidade < 0) {
        printf("Municipio invalido\n");
        return 1;
    }

    caminho_ipc(cidade, path, sizeof path);

    int fd = unix_listen(path);

    if (fd < 0)
        falha("Erro ao criar socket");

    printf("Municipio %s IPC=%s servico=%s\n",
           nomes[cidade], path, servicos[cidade]);

    if (iniciar_thread(avisos, NULL))
        return 1;

    while (1) {
        int c = accept(fd, NULL, NULL);

        if (c < 0)
            continue;

        int *p = malloc(sizeof(int));

        if (p == NULL) {
            close(c);
            continue;
        }

        *p = c;

        if (iniciar_thread(cliente, p)) {
            free(p);
            close(c);
        }
    }
}
