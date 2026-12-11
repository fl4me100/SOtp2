#include <stdio.h>
#include <pthread.h>
#include "bolsa.h"

static int falhas = 0;

// regista o resultado de cada verificação
static void verifica(const char *descricao, int condicao) {
    printf("[%s] %s\n", condicao ? "OK" : "FALHOU", descricao);
    if (!condicao) falhas++;
}

// soma dos saldos de todas as contas
static int64_t total_saldo(void) {
    int64_t s = 0;
    for (int i = 0; i < g_mercado.n_contas; i++)
        s += g_mercado.contas[i].saldo + g_mercado.contas[i].saldo_reservado;
    return s;
}

// soma dos títulos de uma ação em todas as contas
static int total_titulos(int acao) {
    int s = 0;
    for (int i = 0; i < g_mercado.n_contas; i++)
        s += g_mercado.contas[i].titulos[acao] + g_mercado.contas[i].titulos_reservados[acao];
    return s;
}

// arranca e pára a clearing; ao parar, ela despacha primeiro tudo o que estiver na fila
static pthread_t clr;
static void arrancar_clearing(void) {
    g_mercado.a_correr = 1;
    pthread_create(&clr, NULL, clearing_thread, NULL);
}
static void parar_clearing(void) {
    g_mercado.a_correr = 0;
    pthread_join(clr, NULL);
}

static Transacao nova_tx(int compra, int venda, int acao, int qtd, int64_t preco) {
    Transacao tx = { .id = mercado_novo_id(),
                     .conta_compra_id = compra, .conta_venda_id = venda,
                     .acao_id = acao, .quantidade = qtd, .preco = preco };
    return tx;
}

// fase 4: cada thread submete transações em sentido alternado entre as contas 0 e 1
#define N_THREADS 4
#define N_TX      200
static void *submissor(void *arg) {
    int id = *(int *)arg;
    for (int i = 0; i < N_TX; i++) {
        Transacao tx = ((i + id) % 2 == 0) ? nova_tx(0, 1, 0, 1, 10)
                                           : nova_tx(1, 0, 0, 1, 10);
        clearing_submeter(&tx);
    }
    return NULL;
}

int main(void) {
    if (mercado_init(4, 4, 4) != 0) return 1;
    if (log_init("teste_clr.log") != 0) return 1;

    int64_t saldo0   = total_saldo();
    int     titulos0 = total_titulos(0);

    printf("fase 1: transacao normal\n");
    g_mercado.contas[0].saldo -= 5000;
    g_mercado.contas[0].saldo_reservado = 5000;
    g_mercado.contas[1].titulos[0] -= 10;
    g_mercado.contas[1].titulos_reservados[0] = 10;

    arrancar_clearing();
    Transacao t1 = nova_tx(0, 1, 0, 10, 500);
    clearing_submeter(&t1);
    parar_clearing();

    Conta *c0 = &g_mercado.contas[0], *c1 = &g_mercado.contas[1];
    verifica("comprador: saldo desceu 5000",        c0->saldo == 1000000 - 5000);
    verifica("comprador: ganhou 10 titulos",        c0->titulos[0] == 110);
    verifica("comprador: reserva de saldo a 0",     c0->saldo_reservado == 0);
    verifica("vendedor: saldo subiu 5000",          c1->saldo == 1000000 + 5000);
    verifica("vendedor: perdeu 10 titulos",         c1->titulos[0] == 90);
    verifica("vendedor: reserva de titulos a 0",    c1->titulos_reservados[0] == 0);
    verifica("ultimo_preco da acao 0 = 500",        g_mercado.livros[0].ultimo_preco == 500);


    printf("fase 2: transacao rejeitada\n");
    g_mercado.contas[2].saldo = 100;
    saldo0 = total_saldo();                                  // recalcula após alterar o saldo à mão

    arrancar_clearing();
    Transacao t2 = nova_tx(2, 3, 0, 10, 500);
    clearing_submeter(&t2);
    parar_clearing();

    verifica("rejeicao: saldo do comprador intacto", g_mercado.contas[2].saldo == 100);
    verifica("rejeicao: titulos do vendedor intactos", g_mercado.contas[3].titulos[0] == 100);

  
    printf("fase 3: indices invalidos\n");
    arrancar_clearing();
    Transacao t3 = nova_tx(99, 1, 0, 10, 500);
    Transacao t4 = nova_tx(0, 1, 99, 10, 500);
    clearing_submeter(&t3);
    clearing_submeter(&t4);
    parar_clearing();
    verifica("indices invalidos: a clearing terminou sem rebentar", 1);

   
    printf("fase 4: carga (%d threads x %d tx, contas cruzadas)\n", N_THREADS, N_TX);

    for (int c = 0; c < 2; c++) {
        g_mercado.contas[c].titulos[0] = 1000;   // dar títulos suficientes
        g_mercado.contas[c].saldo -= 8000;       // reservar 800 tx x 10
        g_mercado.contas[c].saldo_reservado += 8000;
        g_mercado.contas[c].titulos[0] -= 800;
        g_mercado.contas[c].titulos_reservados[0] += 800;
    }

    saldo0   = total_saldo();
    titulos0 = total_titulos(0);

    arrancar_clearing();
    pthread_t sub[N_THREADS];
    int ids[N_THREADS];
    for (int i = 0; i < N_THREADS; i++) {
        ids[i] = i;
        pthread_create(&sub[i], NULL, submissor, &ids[i]);
    }
    for (int i = 0; i < N_THREADS; i++) pthread_join(sub[i], NULL);
    parar_clearing();                                        // so termina depois de despachar tudo

    verifica("carga: sem deadlock (a clearing terminou)", 1);
    verifica("carga: soma dos saldos conservada",    total_saldo() == saldo0);
    verifica("carga: soma dos titulos conservada",   total_titulos(0) == titulos0);

    log_close();
    mercado_destroy();

    printf("\n%s (%d falhas)\n", falhas == 0 ? "TUDO OK" : "HA FALHAS", falhas);
    return falhas;
}