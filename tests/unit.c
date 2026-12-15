#include "comum.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    uint64_t id = gerar_id((UINT64_C(1) << 43) - 1, 31, 65535);
    assert(id == UINT64_MAX);
    assert(id_estado(id) == 31 && id_municipio(id) == 65535);
    assert(gerar_id(UINT64_C(1) << 43, 1, 11) == 0);
    puts("OK campos de 64 bits e limites");
    bool ok[N] = {0};
    ok[3] = true;
    assert(selecionar_destino(0, ok) == 3);
    puts("OK destino em outro estado");
    ok[2] = true;
    assert(selecionar_destino(0, ok) == 2);
    ok[1] = true;
    assert(selecionar_destino(0, ok) == 1);
    puts("OK prioridade estadual e ordem do cadastro");
    ok[0] = true;
    assert(selecionar_destino(0, ok) == 0);
    puts("OK prioridade local");
    ok[0] = ok[1] = ok[2] = ok[3] = false;
    assert(selecionar_destino(0, ok) == -1);
    assert(selecionar_destino(-1, ok) == -1);
    puts("OK ausencia de destino e indice invalido");
    return 0;
}
