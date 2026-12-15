"""Executa os processos C reais; Python serve apenas como orquestrador de testes."""
import concurrent.futures as cf
import os, pathlib, re, socket, subprocess, tempfile, time
ROOT=pathlib.Path(__file__).resolve().parents[1]
CITIES=[(1,11),(1,12),(1,13),(2,21),(2,22),(2,23)]

def main():
    with tempfile.TemporaryDirectory(prefix='sd-') as td:
        env=dict(os.environ,SD_IPC_DIR=td,SD_PORTA_BASE=str(18000+os.getpid()%10000))
        for key in ['SD_FEDERAL_HOST','SD_ESTADO1_HOST','SD_ESTADO2_HOST']:env[key]='127.0.0.1'
        procs=[]; logs={}
        def start(name,*args):
            f=open(pathlib.Path(td)/(name+'-'+ '-'.join(map(str,args))+'.log'),'w+');p=subprocess.Popen([str(ROOT/'bin'/name),*map(str,args)],env=env,stdout=f,stderr=subprocess.STDOUT);procs.append((p,f));logs[(name,*args)]=f;return p
        def call(name,*args):
            p=subprocess.run([str(ROOT/'bin'/name),*map(str,args)],env=env,text=True,capture_output=True,timeout=12);return p.stdout.strip() or p.stderr.strip()
        def user(city,*args):return call('usuario',*city,*args)
        def wait(fn,seconds=8):
            end=time.monotonic()+seconds
            while time.monotonic()<end:
                r=fn()
                if r:return r
                time.sleep(.15)
            raise AssertionError('timeout aguardando estado')
        def key(r):return int(re.search(r'chave=(\d+)',r)[1])
        def check(label,condition):assert condition,label;print('OK',label,flush=True)
        try:
            start('federal');start('estado',1);start('estado',2)
            for c in CITIES:start('municipio',*c)
            wait(lambda:all(pathlib.Path(td,f'rotas-{e}-{m}.sock').exists() for e,m in CITIES))
            r=wait(lambda:(r if (r:=user((1,11),'REGISTER','00000000011')).startswith('OK') else None));uid=int(r.split('=')[1]);check('cadastro estadual e ID',uid==(1<<21)|(1<<16)|11)
            check('cadastro idempotente',user((1,11),'REGISTER','00000000011')==r)
            check('ID inexistente recusado','usuario_nao_validado' in user((1,11),'REQUEST',uid+(100<<21),'consulta:clinica',1))
            r=user((1,11),'REQUEST',uid,'consulta:clinica',1);check('atendimento local',r.startswith('OK') and 'destino=1/11' in r)
            check('repeticao de solicitacao sem novo consumo',user((1,11),'REQUEST',uid,'consulta:clinica',1)==r and 'usados=1' in user((1,11),'STATUS'))
            r=user((1,11),'REQUEST',uid,'vacina:gripe',2);check('encaminhamento prioritario no mesmo estado',r.startswith('ENCAMINHAR') and 'destino=1/12' in r and 'local=Goiania' in r);k=key(r)
            check('chave recusada em destino errado','chave_invalida' in user((1,13),'USE',uid,'vacina:gripe',k))
            check('chave recusada para servico errado','chave_invalida' in user((1,12),'USE',uid,'consulta:clinica',k))
            r=user((1,12),'USE',uid,'vacina:gripe',k);check('uso e reuso idempotente de chave',r.startswith('OK') and user((1,12),'USE',uid,'vacina:gripe',k)==r and 'usados=1' in user((1,12),'STATUS'))
            r=user((1,11),'REQUEST',uid,'vacina:hepatite',3);check('encaminhamento interestadual','ENCAMINHAR' in r and 'destino=2/21' in r and 'local=Brasilia' in r);k=key(r);check('atendimento interestadual',user((2,21),'USE',uid,'vacina:hepatite',k).startswith('OK'))
            # Pausa municipio de origem para observar a fila pendente sem corrida com ACK.
            import signal
            origin=procs[3][0];origin.send_signal(signal.SIGSTOP)
            r=user((1,12),'REQUEST',uid,'vacina:gripe',4);check('atendimento direto fora da origem',r.startswith('OK'))
            wait(lambda:'federal=1 estado_resposta=1' in call('federal','PENDING',1) or 'federal=2 estado_resposta=2' in call('federal','PENDING',1) or 'federal=3 estado_resposta=3' in call('federal','PENDING',1))
            check('federal consulta estado com aviso pendente',True);origin.send_signal(signal.SIGCONT)
            wait(lambda:'federal=0 estado_resposta=0' in call('federal','PENDING',1));check('notificacoes entregues e confirmadas',True)
            # 1/13 tem apenas cardiologia; sem alternativa, exatamente 50 aprovacoes.
            with cf.ThreadPoolExecutor(max_workers=16) as pool:
                results=list(pool.map(lambda i:user((1,13),'REQUEST',uid,'consulta:cardiologia',100+i),range(80)))
            check('concorrencia 50 OK / 30 negados',sum(x.startswith('OK') for x in results)==50 and sum('sem_servico_disponivel' in x for x in results)==30)
            check('cota fisica de 50','usados=50' in user((1,13),'STATUS'))
            r=user((1,11),'REQUEST',uid,'vacina:gripe',999);check('reserva nao utilizada',r.startswith('ENCAMINHAR'));k=key(r)
            # 53 externos realizados (2 gripe, 1 hepatite, 50 cardiologia): 50 debitados e 3 carregados.
            check('debito apenas de atendimento efetivo','debito=53' in user((1,11),'STATUS'))
            check('virada mensal',call('federal','ROLLOVER')=='OK mes=2')
            check('debito limitado e saldo residual','cota=0 usados=0 reservados=0 debito=3' in user((1,11),'STATUS'))
            check('reserva expira','chave_expirada' in user((1,12),'USE',uid,'vacina:gripe',k))
            check('destino renovado sem exceder 50','cota=50 usados=0' in user((1,13),'STATUS'))
            check('segunda virada aplica saldo residual',call('federal','ROLLOVER')=='OK mes=3' and 'cota=47' in user((1,11),'STATUS'))
            r=user((1,12),'REGISTER','00000000012');uid2=int(r.split('=')[1])
            for i in range(50):
                assert user((1,12),'REQUEST',uid2,'vacina:gripe',2000+i).startswith('OK')
            r=user((1,12),'REQUEST',uid2,'vacina:gripe',2050)
            check('cota local esgotada gera encaminhamento alternativo','ENCAMINHAR' in r and 'destino=2/22' in r and 'local=Taguatinga' in r)
            # Protocolo TCP recebe mensagens fragmentadas.
            with socket.create_connection(('127.0.0.1',int(env['SD_PORTA_BASE']))) as s:
                s.sendall(b'STA');s.sendall(b'TUS 0\n');check('TCP fragmentado',b'STATUS' in s.recv(1024))
            print('TODOS OS TESTES DE INTEGRACAO PASSARAM',flush=True)
        finally:
            for p,f in procs:
                if p.poll() is None:
                    p.kill()
                p.wait();f.close()
if __name__=='__main__':main()
