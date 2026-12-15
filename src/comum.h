#ifndef COMUM_H
#define COMUM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define MSG 1024
#define N 6
#define LIMIT 50
#define MAX_EVENTS 4096
#define RPC_PROG 0x31234567UL
#define RPC_VERS 1UL
#define RPC_CALL 1UL

extern const int estados[N], municipios[N];
extern const char *nomes[N];
extern const char *servicos[N];
uint64_t gerar_id(uint64_t pessoa, unsigned estado, unsigned municipio);
unsigned id_estado(uint64_t id);
unsigned id_municipio(uint64_t id);
int cidade_id(uint64_t id);
int cidade_indice(unsigned estado, unsigned municipio);
int selecionar_destino(int solicitante, const bool elegivel[N]);
bool servico_valido(const char *s);
bool numero(const char *s, uint64_t *v);
const char *host_estado(int estado);
const char *host_federal(void);
int porta_federal(void);
int porta_estado(int e);
int porta_rpc(int e);
void caminho_ipc(int cidade, char *out, size_t n);
int tcp_listen(int porta);
int unix_listen(const char *path);
int ler_linha(int fd, char *out, size_t n);
int enviar_linha(int fd, const char *s);
int tcp_call(const char *host, int port, const char *req, char *res);
int unix_call(const char *path, const char *req, char *res);
int rpc_call_estado(int estado, const char *req, char *res);
int campos(char *s, char *v[], int max);
void falha(const char *s);
#endif