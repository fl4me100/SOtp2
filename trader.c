#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "bolsa.h"

void *trader_thread(void *arg) {
    Trader *t = (Trader *)arg;
    unsigned int seed = t->id + 1;   // semente própria de cada trader

    while (g_mercado.a_correr) {
        // escolher a ação e o tipo de forma aleatória
        int acao = rand_r(&seed) % g_mercado.n_acoes;
        TipoOrdem tipo = (rand_r(&seed) % 2 == 0) ? COMPRA : VENDA;

        // TODO: ler o ultimo_preco do livro desta ação (ver nota 2)
        OrderBook *livro = &g_mercado.livros[acao];
        pthread_mutex_lock(&livro->mutex);
        int64_t base = livro->ultimo_preco; // lê o ultimo preco do livro desta ação
        pthread_mutex_unlock(&livro->mutex);

        int64_t variacao = base / 20; // variacao de 5%
        int64_t preco = (base - variacao) +  (rand_r(&seed) % (2 * variacao + 1)); // com a variacão de 5%, começa em 95% e faz aleatoriamente até ao máximo de 105%
        if (preco < 1) preco = 1;

        int quantidade = 1 + rand_r(&seed) % 10; // escolhe uma quantidade aleatoria entre 1 e 10

        Ordem o = {0};
        o.id = mercado_novo_id();
        o.trader_id = t->id;
        o.conta_id = t->conta_id;
        o.acao_id = acao;
        o.tipo = tipo;
        o.preco_limite = preco;
        o.quantidade = quantidade;

        livro_submeter_ordem(&o); // submete a ordem no livro

        // verificar se foi abortado
        pthread_mutex_lock(&t->notif_mutex);
        bool abortado = (t->abortado);
        uint64_t ordem_abortada = t->ordem_abortada_id;
        t->abortado = false;
        pthread_mutex_unlock(&t->notif_mutex);

        if (abortado){
            log_evento("TRADER", "Trader %d: ordem %lu abortada por deadlock",t->id, (unsigned long)ordem_abortada);
        }

        usleep(10000); // pausa de 10ms
    }
    return NULL;
}