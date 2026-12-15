#include "comum.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    uint64_t e, m;
    int c;
    if (argc < 4 || !numero(argv[1], &e) || e > 31 || !numero(argv[2], &m) || m > 65535 ||
        (c = cidade_indice((unsigned)e, (unsigned)m)) < 0) {
        fprintf(stderr, "uso: usuario ESTADO MUNICIPIO REGISTER CPF | REQUEST ID SERVICO NONCE | "
                        "USE ID SERVICO CHAVE | STATUS\n");
        return 2;
    }
    char path[108], q[MSG] = "", r[MSG];
    size_t used = 0;
    for (int i = 3; i < argc; i++) {
        int n = snprintf(q + used, sizeof q - used, "%s%s", i > 3 ? " " : "", argv[i]);
        if (n < 0 || (size_t)n >= sizeof q - used)
            return 2;
        used += (size_t)n;
    }
    caminho_ipc(c, path, sizeof path);
    if (unix_call(path, q, r))
        falha("IPC usuario");
    puts(r);
    return strncmp(r, "ERRO", 4) == 0;
}
