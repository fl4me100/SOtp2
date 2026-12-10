#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "bolsa.h"

#define DEF_TRADERS 8
#define DEF_CONTAS  4
#define DEF_ACOES   3
#define DEF_DURACAO 5

// le o argumento numero pos como inteiro; se nao existir, devolve o valor por defeito
static int arg_int(int argc, char **argv, int pos, int def) {
    return (argc > pos) ? atoi(argv[pos]) : def;
}

// dinheiro total do mercado  em todas as contas
static int64_t soma_dinheiro(void) {
    int64_t total = 0;
    for (int c = 0; c < g_mercado.n_contas; c++) {
        pthread_mutex_lock(&g_mercado.contas[c].mutex);
        total += g_mercado.contas[c].saldo + g_mercado.contas[c].saldo_reservado;
        pthread_mutex_unlock(&g_mercado.contas[c].mutex);
    }
    return total;
}

// titulos totais de uma acao  em todas as contas
static int soma_titulos(int acao) {
    int total = 0;
    for (int c = 0; c < g_mercado.n_contas; c++) {
        pthread_mutex_lock(&g_mercado.contas[c].mutex);
        total += g_mercado.contas[c].titulos[acao] + g_mercado.contas[c].titulos_reservados[acao];
        pthread_mutex_unlock(&g_mercado.contas[c].mutex);
    }
    return total;
}

/*
Acorda todas as threads que estejam a dormir em variaveis de condicao.
O broadcast faz-se com o mutex trancado: assim nenhuma thread pode verificar
 a_correr, ainda ver 1 e adormecer logo a seguir sem receber este aviso.
*/
static void acordar_todos(void) {
    for (int a = 0; a < g_mercado.n_acoes; a++) {
        pthread_mutex_lock(&g_mercado.livros[a].mutex);
        pthread_cond_broadcast(&g_mercado.livros[a].cond);
        pthread_mutex_unlock(&g_mercado.livros[a].mutex);
    }
    for (int c = 0; c < g_mercado.n_contas; c++) {
        pthread_mutex_lock(&g_mercado.contas[c].mutex);
        pthread_cond_broadcast(&g_mercado.contas[c].cond);
        pthread_mutex_unlock(&g_mercado.contas[c].mutex);
    }
}

int main(int argc, char **argv) {
    int n_traders = arg_int(argc, argv, 1, DEF_TRADERS);
    int n_contas  = arg_int(argc, argv, 2, DEF_CONTAS);
    int n_acoes   = arg_int(argc, argv, 3, DEF_ACOES);
    int duracao   = arg_int(argc, argv, 4, DEF_DURACAO);
    if (duracao < 1) duracao = 1;

    if (mercado_init(n_acoes, n_contas, n_traders) != 0) {
        fprintf(stderr, "Argumentos invalidos (maximos: %d traders, %d contas, %d acoes)\n",
                MAX_TRADERS, MAX_CONTAS, MAX_ACOES);
        return 1;
    }
    if (log_init("bolsa.log") != 0) {
        mercado_destroy();
        return 1;
    }

    // totais antes de comecar, para comparar no fim
    int64_t dinheiro_inicial = soma_dinheiro();
    int titulos_iniciais[MAX_ACOES];
    for (int a = 0; a < n_acoes; a++) titulos_iniciais[a] = soma_titulos(a);

    log_evento("MAIN", "inicio: %d traders, %d contas, %d acoes, %d s",
               n_traders, n_contas, n_acoes, duracao);

    // lanca a clearing house, o supervisor e os traders
    pthread_t clearing, supervisor, traders[MAX_TRADERS];
    int traders_lancados = 0;

    if (pthread_create(&clearing, NULL, clearing_thread, NULL) != 0 ||
        pthread_create(&supervisor, NULL, supervisor_thread, NULL) != 0) {
        fprintf(stderr, "Erro ao criar as threads da clearing house ou do supervisor\n");
        return 1;
    }
    for (int i = 0; i < n_traders; i++) {
        if (pthread_create(&traders[i], NULL, trader_thread, &g_mercado.traders[i]) != 0) {
            fprintf(stderr, "Erro ao criar o trader %d\n", i);
            break;   // continua so com os que foram criados
        }
        traders_lancados++;
    }

    sleep(duracao);   // a simulacao corre durante este tempo

    // terminar: baixar o interruptor e acordar quem estiver a dormir
    g_mercado.a_correr = 0;
    acordar_todos();

    for (int i = 0; i < traders_lancados; i++) pthread_join(traders[i], NULL);
    pthread_join(supervisor, NULL);
    pthread_join(clearing, NULL);

    // verificar que nada se criou nem se perdeu
    int ok = 1;
    int64_t dinheiro_final = soma_dinheiro();
    printf("dinheiro total: %ld -> %ld\n", (long)dinheiro_inicial, (long)dinheiro_final);
    if (dinheiro_final != dinheiro_inicial) ok = 0;
    for (int a = 0; a < n_acoes; a++) {
        int final = soma_titulos(a);
        printf("titulos da acao %d: %d -> %d\n", a, titulos_iniciais[a], final);
        if (final != titulos_iniciais[a]) ok = 0;
    }
    printf("%s\n", ok ? "CONSERVACAO OK" : "CONSERVACAO FALHOU");
    log_evento("MAIN", "fim: conservacao %s", ok ? "OK" : "FALHOU");

    log_close();
    mercado_destroy();
    return ok ? 0 : 1;
}