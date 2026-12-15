/*
 * Contrato do RPC entre o cliente e o servidor estadual.
 * o cliente manda um comando em texto
 * (ex.: "REGISTER 3 12345678901") e recebe a resposta também
 * (ex.: "OK id=42").
 *
 * Os números abaixo precisam ser iguais aos do comum.h
 * (RPC_PROG, RPC_VERS, RPC_CALL e MSG).
 */
program SAUDE_PROG {                  /* identificador do serviço */
    version SAUDE_VERS {              /* versão 1 do serviço */
        mensagem EXECUTAR(mensagem) = 1;  
    } = 1;
} = 0x31234567;               
