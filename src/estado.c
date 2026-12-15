#include "comum.h"
#include <inttypes.h>
#include <pthread.h>
#include <rpc/rpc.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    char cpf[12];
    uint64_t id;
} Usuario;
typedef struct {
    uint64_t chave, id;
    int origem, destino;
    char servico[40];
    bool confirmado;
} Aviso;

static Usuario usuarios[MAX_EVENTS];
static Aviso avisos[MAX_EVENTS];
static int total_usuarios, total_avisos, estado;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static bool ler_municipio(const char *texto, uint64_t *cidade) {
    return numero(texto, cidade) && *cidade < N && estados[*cidade] == estado;
}

static bool comando(char **partes, int n, int esperado, const char *nome) {
    return n == esperado && strcmp(partes[0], nome) == 0;
}

static int buscar_aviso(uint64_t chave) {
    for (int i = 0; i < total_avisos; i++) {
        if (avisos[i].chave == chave)
            return i;
    }
    return -1;
}

static bool cpf_valido(const char *s) {
    uint64_t valor;
    return strlen(s) == 11 && numero(s, &valor);
}

// Guarda uma notificacao recebida do federal, sem repetir a chave.
static void guardar_aviso(char **partes, char *resposta) {
    uint64_t chave, id, origem, destino;
    if (!numero(partes[1], &chave) || !numero(partes[2], &id))
        return;
    if (!ler_municipio(partes[3], &origem) || !numero(partes[4], &destino))
        return;
    if (destino >= N || cidade_id(id) != (int)origem || !servico_valido(partes[5]))
        return;
    if (buscar_aviso(chave) >= 0) {
        strcpy(resposta, "OK");
        return;
    }
    if (total_avisos == MAX_EVENTS) {
        strcpy(resposta, "ERRO fila_cheia");
        return;
    }
    Aviso *a = &avisos[total_avisos++];
    a->chave = chave;
    a->id = id;
    a->origem = (int)origem;
    a->destino = (int)destino;
    a->confirmado = false;
    strcpy(a->servico, partes[5]);
    strcpy(resposta, "OK");
    printf("NOTIFICACAO_ESTADO estado=%d chave=%" PRIu64 "\n", estado, chave);
}

static void controle(char *pedido, char *resposta) {
    char *partes[7];
    int quantidade = campos(pedido, partes, 7);
    uint64_t id;
    strcpy(resposta, "ERRO comando_invalido");
    if (comando(partes, quantidade, 2, "VERIFY") && numero(partes[1], &id)) {
        strcpy(resposta, "ERRO desconhecido");
        for (int i = 0; i < total_usuarios; i++)
            if (usuarios[i].id == id) {
                strcpy(resposta, "OK");
                break;
            }
    } else if (comando(partes, quantidade, 1, "PENDING")) {
        int pendentes = 0;
        for (int i = 0; i < total_avisos; i++)
            if (!avisos[i].confirmado)
                pendentes++;
        snprintf(resposta, MSG, "%d", pendentes);
    } else if (comando(partes, quantidade, 6, "DELIVER")) {
