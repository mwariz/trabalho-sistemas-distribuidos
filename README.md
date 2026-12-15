# Trabalho de Sistemas Distribuídos — Sistema de Saúde

Sistema distribuído em C que simula o agendamento e encaminhamento de atendimentos de saúde em três níveis (**Federal**, **Estadual** e **Municipal**), utilizando **TCP**, **ONC RPC (`libtirpc`)** e **Unix Domain Sockets**.

## Arquitetura

- **`src/federal.c`**: servidor central (TCP) que gerencia cotas mensais (limite de 50 atendimentos por município), encaminhamento com prioridade (local → mesmo estado → outro estado), chaves de reserva/uso, débitos intermunicipais, virada mensal (`ROLLOVER`) e envio de notificações aos estados.
- **`src/estado.c`**: servidor estadual (`1` ou `2`) que gerencia o cadastro de cidadãos (ID de 64 bits com pessoa, estado e município) e a fila de notificações. Comunica-se com o servidor federal via **TCP** e atende os municípios via **ONC RPC**.
- **`src/municipio.c`**: servidor municipal que atende os clientes locais via **Unix Domain Socket**, encaminha operações ao servidor estadual via **ONC RPC** e consome periodicamente os avisos destinados ao município de origem (`NOTICE`/`ACK`).
- **`src/usuario.c`**: cliente de linha de comando para enviar comandos ao município (`REGISTER`, `REQUEST`, `USE`, `STATUS`).
- **`src/comum.h` / `src/comum.c`**: funções compartilhadas de rede (TCP, Unix socket, ONC RPC), catálogo de municípios/serviços e manipulação de IDs.
- **`src/saude.x`**: especificação do contrato ONC RPC entre município e estado.

## Requisitos

O projeto utiliza sockets POSIX/Unix, `pthread` e `libtirpc`, portanto deve ser compilado e executado em **Linux** (ou **WSL** no Windows).

No Ubuntu/Debian (ou WSL):

```bash
sudo apt update
sudo apt install -y gcc libtirpc-dev python3
```

## Compilação

Na raiz do projeto, crie a pasta `bin/` e compile os binários:

```bash
mkdir -p bin
CFLAGS="-Wall -Wextra -Isrc -I/usr/include/tirpc"
LDFLAGS="-pthread -ltirpc"

gcc $CFLAGS src/federal.c   src/comum.c -o bin/federal   $LDFLAGS
gcc $CFLAGS src/estado.c    src/comum.c -o bin/estado    $LDFLAGS
gcc $CFLAGS src/municipio.c src/comum.c -o bin/municipio $LDFLAGS
gcc $CFLAGS src/usuario.c   src/comum.c -o bin/usuario   $LDFLAGS
gcc $CFLAGS tests/unit.c    src/comum.c -o bin/unit      $LDFLAGS
```

## Municípios e Serviços

| Estado | Município | Nome | Serviço |
|---|---|---|---|
| `1` | `11` | Aparecida | `consulta:clinica` |
| `1` | `12` | Goiânia | `vacina:gripe` |
| `1` | `13` | Anápolis | `consulta:cardiologia` |
| `2` | `21` | Brasília | `vacina:hepatite` |
| `2` | `22` | Taguatinga | `vacina:gripe` |
| `2` | `23` | Gama | `consulta:clinica` |

## Execução e Testes Manuais

### 1. Subir os servidores

Limpe sockets antigos em `/tmp` e inicie o servidor federal, os 2 estados e os 6 municípios (em background no mesmo terminal, ou sem `&` em terminais separados para acompanhar cada log):

```bash
rm -f /tmp/rotas-*.sock

./bin/federal &
./bin/estado 1 &
./bin/estado 2 &
./bin/municipio 1 11 &
./bin/municipio 1 12 &
./bin/municipio 1 13 &
./bin/municipio 2 21 &
./bin/municipio 2 22 &
./bin/municipio 2 23 &
```

### 2. Executar comandos de teste

1. **Cadastrar um cidadão** em Aparecida (`1 11`):
   ```bash
   ./bin/usuario 1 11 REGISTER 00000000011
   # Saída esperada: OK id=2162699
   ```

2. **Solicitar atendimento local** (`consulta:clinica` disponível em `1 11`; o último argumento é o `nonce`):
   ```bash
   ./bin/usuario 1 11 REQUEST 2162699 consulta:clinica 1
   ```

3. **Solicitar encaminhamento no mesmo estado** (`vacina:gripe` encaminha para Goiânia `1 12`):
   ```bash
   ./bin/usuario 1 11 REQUEST 2162699 vacina:gripe 2
   # Saída esperada: ENCAMINHAR chave=2 destino=1/12 local=Goiania
   ```
   Efetivar o atendimento no município de destino usando a chave retornada:
   ```bash
   ./bin/usuario 1 12 USE 2162699 vacina:gripe 2
   ```

4. **Solicitar encaminhamento interestadual** (`vacina:hepatite` encaminha para Brasília `2 21`):
   ```bash
   ./bin/usuario 1 11 REQUEST 2162699 vacina:hepatite 3
   ./bin/usuario 2 21 USE 2162699 vacina:hepatite 3
   ```

5. **Consultar status e executar comandos administrativos no Federal**:
   ```bash
   ./bin/usuario 1 11 STATUS
   ./bin/federal PENDING 1
   ./bin/federal ROLLOVER
   ./bin/usuario 1 11 STATUS
   ```

### 3. Encerrar os servidores

```bash
pkill -f 'bin/(federal|estado|municipio)'
rm -f /tmp/rotas-*.sock
```

## Testes Automatizados

- **Testes unitários** (geração/decodificação de IDs de 64 bits e prioridade de seleção de destino):
  ```bash
  ./bin/unit
  ```

- **Testes de integração** (sobe todos os processos C automaticamente e valida cadastro, idempotência, encaminhamentos, notificações pendentes, concorrência, virada mensal e TCP fragmentado):
  ```bash
  python3 tests/integracao.py
  ```

- **Demonstração interativa**:
  ```bash
  python3 demo.py
  ```

## Execução Distribuída (Variáveis de Ambiente)

Por padrão, todos os processos usam `127.0.0.1`, porta base `7000` e sockets Unix em `/tmp`. Para executar os servidores em máquinas diferentes ou em outras portas, configure:

| Variável | Padrão | Descrição |
|---|---|---|
| `SD_PORTA_BASE` | `7000` | Porta base (`federal` = base, `estado` TCP = base + e, `estado` RPC = base + 10 + e) |
| `SD_IPC_DIR` | `/tmp` | Diretório dos sockets Unix dos municípios |
| `SD_FEDERAL_HOST` | `127.0.0.1` | Host/IP do servidor federal |
| `SD_ESTADO1_HOST` | `127.0.0.1` | Host/IP do servidor estadual 1 |
| `SD_ESTADO2_HOST` | `127.0.0.1` | Host/IP do servidor estadual 2 |
