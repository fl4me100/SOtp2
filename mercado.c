#include <stdio.h>
#include "bolsa.h"
#include <pthread.h>

Mercado g_mercado;


uint64_t mercado_novo_id(){ // adiciona 1 ao id de forma segura, com mutex
    pthread_mutex_lock(&g_mercado.id_mutex);
    uint64_t id = g_mercado.proximo_id;
    g_mercado.proximo_id++;
    pthread_mutex_unlock(&g_mercado.id_mutex);
    return id;
}

int mercado_init(int n_acoes, int n_contas, int n_traders){
    if (n_acoes < 1 || n_acoes > MAX_ACOES) return -1;
    if (n_contas < 1 || n_contas > MAX_CONTAS) return -1;
    if (n_traders < 1 || n_traders > MAX_TRADERS) return -1;

    g_mercado.n_acoes = n_acoes;
    g_mercado.n_contas = n_contas;
    g_mercado.n_traders = n_traders;
    pthread_mutex_init(&g_mercado.id_mutex, NULL);
    g_mercado.proximo_id = 1;
    g_mercado.a_correr = 1;

    for (int i=0; i<n_contas;i++){ //gerar contas
        Conta *c = &g_mercado.contas[i];
        c->id = i;
        pthread_mutex_init(&c->mutex, NULL);
        pthread_cond_init(&c->cond, NULL);
        c->saldo = 1000000;          // 10.000 € em cêntimos
        c->saldo_reservado = 0;
        for (int a = 0; a < n_acoes; a++) {
            c->titulos[a] = 100;
            c->titulos_reservados[a] = 0;
        }
    }

    for (int i=0; i<n_acoes;i++){ //gerar acoes
        OrderBook *l = &g_mercado.livros[i];
        l->acao_id = i;
        pthread_mutex_init(&l->mutex, NULL);
        pthread_cond_init(&l->cond, NULL);
        l->ultimo_preco = 500 + i * 100;
        l->n_compras = 0;
        l->n_vendas = 0;
    }

    for (int i=0; i<n_traders;i++){ // gerar traders
        Trader *t = &g_mercado.traders[i];
        t->id = i;
        t->conta_id = i % n_contas;
        pthread_mutex_init(&t->notif_mutex, NULL);
        pthread_cond_init(&t->notif_cond, NULL);
        t->abortado = false;
        t->ordem_abortada_id = 0;
    }

    return 0;
}

void mercado_destroy() {

    for (int i = 0; i < g_mercado.n_contas; i++) { // remover contas
        Conta *c = &g_mercado.contas[i];
        pthread_mutex_destroy(&c->mutex);
        pthread_cond_destroy(&c->cond);
    }

    for (int i=0; i<g_mercado.n_acoes;i++){ //remover acoes
        OrderBook *l = &g_mercado.livros[i];
        pthread_mutex_destroy(&l->mutex);
        pthread_cond_destroy(&l->cond);
    }

    for (int i=0; i<g_mercado.n_traders;i++){ // remover traders
        Trader *t = &g_mercado.traders[i];
        pthread_mutex_destroy(&t->notif_mutex);
        pthread_cond_destroy(&t->notif_cond);
    }

    pthread_mutex_destroy(&g_mercado.id_mutex);
}