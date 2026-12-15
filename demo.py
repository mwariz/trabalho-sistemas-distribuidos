import os
from pathlib import Path
import subprocess
import tempfile
import time

PASTA = Path(__file__).resolve().parent
CIDADES = [(1, 11), (1, 12), (1, 13), (2, 21), (2, 22), (2, 23)]


def iniciar(nome, argumentos, ambiente, processos, logs):
    comando = [str(PASTA / 'bin' / nome)] + argumentos
    arquivo = Path(ambiente['SD_IPC_DIR']) / ('-'.join([nome] + argumentos) + '.log')

    with arquivo.open('w') as log:
        processo = subprocess.Popen(comando, env=ambiente, stdout=log,
                                    stderr=subprocess.STDOUT)

    processos.append(processo)
    logs.append(arquivo)


def executar(comando, ambiente):
    print('$', ' '.join(comando))
    programa = str(PASTA / 'bin' / comando[0])
    resultado = subprocess.run([programa] + comando[1:], env=ambiente,
                               capture_output=True, text=True, timeout=15)
    resposta = resultado.stdout.strip() or resultado.stderr.strip()
    print(resposta)
    return resposta


def obter_campo(resposta, nome):
    # Exemplo: extrai 2 de "ENCAMINHAR chave=2 destino=1/12".
    for parte in resposta.split():
        if parte.startswith(nome + '='):
            return parte.split('=', 1)[1]
    raise RuntimeError('Campo ' + nome + ' não encontrado: ' + resposta)


def demonstrar(ambiente):
    resposta = executar(['usuario', '1', '11', 'REGISTER', '00000000011'], ambiente)
    id_usuario = obter_campo(resposta, 'id')
    executar(['usuario', '1', '11', 'REQUEST', id_usuario, 'consulta:clinica', '1'], ambiente)

    vacinas = [('vacina:gripe', '2'), ('vacina:hepatite', '3')]
    for servico, numero in vacinas:
        resposta = executar(['usuario', '1', '11', 'REQUEST', id_usuario, servico, numero], ambiente)
        chave = obter_campo(resposta, 'chave')
        estado, municipio = obter_campo(resposta, 'destino').split('/')
        executar(['usuario', estado, municipio, 'USE', id_usuario, servico, chave], ambiente)

    time.sleep(3)
    executar(['federal', 'PENDING', '1'], ambiente)
    executar(['usuario', '1', '11', 'STATUS'], ambiente)
    executar(['federal', 'ROLLOVER'], ambiente)
    executar(['usuario', '1', '11', 'STATUS'], ambiente)


def menu(ambiente, logs):
    print('\nComandos: usuario ... | federal ... | logs | sair')
    while True:
        try:
            comando = input('sd> ').split()
        except EOFError:
            break

        if not comando:
            continue
        if comando == ['sair']:
            break
        if comando == ['logs']:
            for arquivo in logs:
                print('---', arquivo.name, '---')
                print(arquivo.read_text()[-3000:])
        elif comando[0] in ('usuario', 'federal'):
            executar(comando, ambiente)
        else:
            print('Comando inválido.')


def main():
    for nome in ('federal', 'estado', 'municipio', 'usuario'):
        if not (PASTA / 'bin' / nome).exists():
            subprocess.run(['make'], cwd=PASTA, check=True)
            break

    with tempfile.TemporaryDirectory(prefix='sd-demo-') as pasta:
        ambiente = os.environ.copy()
        ambiente['SD_IPC_DIR'] = pasta
