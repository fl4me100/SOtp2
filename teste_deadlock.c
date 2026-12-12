#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include "bolsa.h"

/*
 * Deadlock REAL com duas threads (traders 0 e 1):
 *   T0 detem o DINHEIRO da conta 0 e espera pelos TITULOS da conta 1
 *   T1 detem os TITULOS da conta 1 e espera pelo DINHEIRO da conta 0
 * Cada uma bloqueia de verdade (pthread_cond_wait, sem timeout). So o
 * supervisor as pode desbloquear: deteta o ciclo, aborta uma (rollback) e
 * essa, ao acordar, liberta o recurso e a outra avanca.
 */

static int falhas = 0;
static void verifica(const char *d, int c) {
    printf("[%s] %s\n", c ? "OK" : "FALHOU", d);
    if (!c) falhas++;
}

// se o supervisor nao resolver o deadlock, o teste falha em vez de ficar preso
static void sem_resolucao(int sig) {
    (void)sig;
    const char m[] = "[FALHOU] deadlock nao resolvido em 10 s (supervisor nao atuou)\n";
    write(1, m, sizeof(m) - 1);
    _exit(1);
}

static Recurso din0 = {DINHEIRO, 0}; // dinheiro da conta 0
static Recurso tit1 = {TITULOS,  1}; // titulos da conta 1

static int desbloqueado[2]; // 1 = o recurso que a thread esperava ja esta livre (protegido por notif_mutex)
static int foi_abortada[2]; // resultado de cada thread
static int obteve[2];

static void *trader(void *arg) {
    int i = *(int *)arg, outro = 1 - i;
    Trader *t = &g_mercado.traders[i];
    Recurso meu   = (i == 0) ? din0 : tit1;
    Recurso quero = (i == 0) ? tit1 : din0;

    reg_detem(i, meu); // ja tenho o meu recurso
    reg_espera(i, quero); // e peço o do outro: forma-se o ciclo

    // espera de verdade (sem espera ativa) ate ser abortada ou o recurso ficar livre
    pthread_mutex_lock(&t->notif_mutex);
    while (!t->abortado && !desbloqueado[i])
        pthread_cond_wait(&t->notif_cond, &t->notif_mutex);
    foi_abortada[i] = t->abortado;
    obteve[i]       = desbloqueado[i];
    pthread_mutex_unlock(&t->notif_mutex);

    if (foi_abortada[i]) {
        // vitima: o rollback ja limpou o registo e devolveu a reserva; avisa o outro
        Trader *o = &g_mercado.traders[outro];
        pthread_mutex_lock(&o->notif_mutex);
        desbloqueado[outro] = 1;
        pthread_cond_signal(&o->notif_cond);
        pthread_mutex_unlock(&o->notif_mutex);
    } else {
        // sobrevivente: ja tem o que queria; termina e liberta tudo
        reg_deixa_de_esperar(i, quero);
        reg_detem(i, quero);
        reg_liberta(i, quero);
        reg_liberta(i, meu);
    }
    return NULL;
}

static int log_contem(const char *ficheiro, const char *texto) {
    FILE *f = fopen(ficheiro, "r");
    if (!f) return 0;
    char linha[512]; int achou = 0;
    while (fgets(linha, sizeof linha, f)) if (strstr(linha, texto)) { achou = 1; break; }
    fclose(f);
    return achou;
}

int main(void) {
    signal(SIGALRM, sem_resolucao);
    alarm(10);

    remove("teste_dl.log");
    if (mercado_init(4, 4, 4) != 0) return 1;
    if (log_init("teste_dl.log") != 0) return 1;

    // ordens pendentes com a reserva feita (como em livro.c)
    Ordem compra = { .id = 1, .trader_id = 0, .conta_id = 0, .acao_id = 0, .tipo = COMPRA,
                     .quantidade = 10, .preco_limite = 500, .estado = PENDENTE };
    Ordem venda  = { .id = 2, .trader_id = 1, .conta_id = 1, .acao_id = 1, .tipo = VENDA,
                     .quantidade = 10, .preco_limite = 500, .estado = PENDENTE };
    g_mercado.livros[0].compras[0] = compra;  g_mercado.livros[0].n_compras = 1;
    g_mercado.livros[1].vendas[0]  = venda;   g_mercado.livros[1].n_vendas  = 1;
    g_mercado.contas[0].saldo -= 5000;        g_mercado.contas[0].saldo_reservado = 5000;
    g_mercado.contas[1].titulos[1] -= 10;     g_mercado.contas[1].titulos_reservados[1] = 10;

    pthread_t th[2], sup;
    int ids[2] = {0, 1};
    for (int i = 0; i < 2; i++) pthread_create(&th[i], NULL, trader, &ids[i]);
    sleep(1); // as duas ficam bloqueadas no ciclo
    pthread_create(&sup, NULL, supervisor_thread, NULL);

    for (int i = 0; i < 2; i++) pthread_join(th[i], NULL); // so voltam se o deadlock for resolvido
    g_mercado.a_correr = 0;
    pthread_join(sup, NULL);

    verifica("as duas threads terminaram (deadlock resolvido)", 1);
    verifica("exatamente uma thread foi abortada", foi_abortada[0] + foi_abortada[1] == 1);
    verifica("a vitima (T0) foi abortada, T1 nao",  foi_abortada[0] == 1 && foi_abortada[1] == 0);
    verifica("o sobrevivente (T1) obteve o recurso", obteve[1] == 1);
    verifica("vitima: ordem 1 retirada do livro",    g_mercado.livros[0].n_compras == 0);
    verifica("vitima: saldo devolvido (1000000)",    g_mercado.contas[0].saldo == 1000000);
    verifica("vitima: saldo_reservado a 0",          g_mercado.contas[0].saldo_reservado == 0);
    verifica("trader 0 notificado, ordem abortada = 1",
             g_mercado.traders[0].abortado && g_mercado.traders[0].ordem_abortada_id == 1);
    verifica("trader 1 nao notificado",              !g_mercado.traders[1].abortado);

    log_close();
    verifica("log contem 'deadlock resolvido'", log_contem("teste_dl.log", "deadlock resolvido"));

    mercado_destroy();
    printf("\n%s (%d falhas)\n", falhas == 0 ? "TUDO OK" : "HA FALHAS", falhas);
    return falhas;
}