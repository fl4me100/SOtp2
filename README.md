# Simulador de Bolsa de Valores (SO, Trabalho Prático 2)

Simulador de uma bolsa em C com pthreads: traders que submetem ordens, uma clearing house que liquida as transações e uma thread supervisora que deteta e resolve deadlocks.

Autores: Nuno Gomes (132055) e Sofia Miranda (132000), Turma P1.

## Compilar

```bash
make          # gera o executável ./bolsa
make tsan     # versão com ThreadSanitizer (./bolsa_tsan)
make clean    # apaga executáveis e logs
```

## Executar

```bash
./bolsa [traders] [contas] [ações] [segundos]
```

Valores por defeito: 8 traders, 4 contas, 3 ações, 5 segundos.
Máximos: 32 traders, 32 contas, 8 ações.

Exemplos:

```bash
./bolsa                # simulação normal
./bolsa 32 2 2 5       # alta concorrência: muitos traders, poucas contas e ações
./bolsa 16 1 1 4       # um só livro e uma só conta
```

No fim, o programa verifica a conservação: o dinheiro total e os títulos de cada
ação têm de ser iguais no início e no fim (`CONSERVACAO OK`).
Os eventos ficam registados em `bolsa.log`, com timestamps.

## Testes

```bash
make test
```

Corre os testes unitários (`teste_log`, `teste_registo`, `teste_supervisor`, `teste_clearing`, `teste_deadlock`)
e as três simulações acima.

## Ficheiros

| Ficheiro | Responsabilidade |
|---|---|
| `bolsa.h` | estruturas partilhadas, constantes, ordem global de locks e protótipos |
| `main.c` | arranque, lançamento e junção das threads, verificação de conservação |
| `mercado.c` | criação e destruição do mercado, geração de IDs |
| `livro.c` | livros de ordens: reservas, emparelhamento, esperas e expiração |
| `trader.c` | thread de cada trader |
| `clearing.c` | clearing house: fila de transações e liquidação |
| `registo.c` | matrizes de alocação e de pedido de recursos |
| `supervisor.c` | deteção de deadlocks, escolha da vítima e rollback |
| `logger.c` | registo de auditoria em ficheiro |
| `teste_*.c` | testes (ver o relatório, secção 7) |
