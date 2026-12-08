#include <stdio.h>
#include <time.h>
#include <pthread.h>
#include "bolsa.h"

#define FILA_MAX 1024

static Transacao fila[FILA_MAX];   // buffer circular
static int f_ini = 0;              // posição do mais antigo
static int f_n   = 0;              // quantas transações há na fila
static pthread_mutex_t f_mutex     = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  f_nao_vazia = PTHREAD_COND_INITIALIZER;
static pthread_cond_t  f_nao_cheia = PTHREAD_COND_INITIALIZER;

void clearing_submeter(const Transacao *tx) {
    pthread_mutex_lock(&f_mutex);
    while (f_n == FILA_MAX)                          // fila cheia: espera sem gastar CPU
        pthread_cond_wait(&f_nao_cheia, &f_mutex);

    fila[(f_ini + f_n) % FILA_MAX] = *tx;            // coloca no fim
    f_n++;
    pthread_cond_signal(&f_nao_vazia);               // acorda a clearing
    pthread_mutex_unlock(&f_mutex);
}

static void reg_conta_espera(int conta)  {
    reg_espera(CLEARING_ID, (Recurso){DINHEIRO, conta});
    reg_espera(CLEARING_ID, (Recurso){TITULOS,  conta});
}
static void reg_conta_detem(int conta) {
    reg_deixa_de_esperar(CLEARING_ID, (Recurso){DINHEIRO, conta});
    reg_deixa_de_esperar(CLEARING_ID, (Recurso){TITULOS,  conta});
    reg_detem(CLEARING_ID, (Recurso){DINHEIRO, conta});
    reg_detem(CLEARING_ID, (Recurso){TITULOS,  conta});
}
static void reg_conta_liberta(int conta) {
    reg_liberta(CLEARING_ID, (Recurso){DINHEIRO, conta});
    reg_liberta(CLEARING_ID, (Recurso){TITULOS,  conta});
}

static void liquidar(const Transacao *tx) {
        if (tx->conta_compra_id < 0 || tx->conta_compra_id >= g_mercado.n_contas ||
            tx->conta_venda_id  < 0 || tx->conta_venda_id  >= g_mercado.n_contas ||
            tx->acao_id         < 0 || tx->acao_id         >= g_mercado.n_acoes) {
            log_evento(LOG_REJEITADA, "tx %lu rejeitada: indices invalidos",
                    (unsigned long)tx->id);
            return;
        }
    Conta *comp = &g_mercado.contas[tx->conta_compra_id];
    Conta *vend = &g_mercado.contas[tx->conta_venda_id];
    int64_t valor = tx->preco * tx->quantidade;

    // 1. ordem de locks: conta de id menor primeiro
    int a = tx->conta_compra_id < tx->conta_venda_id ? tx->conta_compra_id : tx->conta_venda_id;
    int b = tx->conta_compra_id < tx->conta_venda_id ? tx->conta_venda_id  : tx->conta_compra_id;

    reg_conta_espera(a);
    pthread_mutex_lock(&g_mercado.contas[a].mutex);
    reg_conta_detem(a);
    if (b != a) {                                    // comprador e vendedor podem ser a mesma conta
         reg_conta_espera(b);
        pthread_mutex_lock(&g_mercado.contas[b].mutex);
        reg_conta_detem(b);
    }

    // 3. verificação de segurança
    int ok = (comp->saldo >= valor) && (vend->titulos[tx->acao_id] >= tx->quantidade);

    if (ok) {
        // comprador: paga, consome a reserva e recebe os títulos
        comp->saldo           -= valor;
        comp->saldo_reservado -= valor;
        comp->titulos[tx->acao_id] += tx->quantidade;

        // vendedor: recebe o dinheiro e entrega os títulos reservados
        vend->saldo += valor;
        vend->titulos[tx->acao_id]            -= tx->quantidade;
        vend->titulos_reservados[tx->acao_id] -= tx->quantidade;

        pthread_cond_broadcast(&comp->cond);
        pthread_cond_broadcast(&vend->cond);
    }

    if (b != a) {
        pthread_mutex_unlock(&g_mercado.contas[b].mutex);
        reg_conta_liberta(b);
    }
    pthread_mutex_unlock(&g_mercado.contas[a].mutex);
    reg_conta_liberta(a);

    // 8. preço da última transação: livro (nível 1) trancado SEM contas trancadas
    if (ok) {
        OrderBook *l = &g_mercado.livros[tx->acao_id];
        pthread_mutex_lock(&l->mutex);
        l->ultimo_preco = tx->preco;
        pthread_cond_broadcast(&l->cond);
        pthread_mutex_unlock(&l->mutex);
    }

    // 9. log, sem nenhum mutex trancado
    if (ok)
        log_evento(LOG_TRANSACAO, "tx %lu: conta %d comprou %d da acao %d a %lld",
                   (unsigned long)tx->id, tx->conta_compra_id, tx->quantidade,
                   tx->acao_id, (long long)tx->preco);
    else
        log_evento(LOG_REJEITADA, "tx %lu rejeitada: saldo ou titulos insuficientes",
                   (unsigned long)tx->id);
}

void *clearing_thread(void *arg) {
    (void)arg;

    for (;;) {
        Transacao tx;

        pthread_mutex_lock(&f_mutex);
        while (f_n == 0) {
            if (!g_mercado.a_correr) {               // sem trabalho e a terminar: sai
                pthread_mutex_unlock(&f_mutex);
                return NULL;
            }
            // espera com timeout de 100 ms, para voltar a verificar a_correr
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 100000000L;
            if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
            pthread_cond_timedwait(&f_nao_vazia, &f_mutex, &ts);
        }

        tx = fila[f_ini];                    // copia a transação mais antiga
        f_ini = (f_ini + 1) % FILA_MAX;      // avança o início (volta a 0 no fim do array)
        f_n--;                               // há menos uma na fila
        pthread_cond_signal(&f_nao_cheia);   // se alguém esperava por espaço, já pode inserir

        pthread_mutex_unlock(&f_mutex);

        liquidar(&tx);                               // fora do mutex da fila
    }
}
