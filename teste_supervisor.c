#include <stdio.h>
#include <unistd.h>
#include <pthread.h>
#include "bolsa.h"

static int falhas = 0;

// regista o resultado de cada verificação
static void verifica(const char *descricao, int condicao) {
    printf("[%s] %s\n", condicao ? "OK" : "FALHOU", descricao);
    if (!condicao) falhas++;
}

int main(void) {
    static int aloc[MAX_THREADS_REG][MAX_RECURSOS];
    static int ped [MAX_THREADS_REG][MAX_RECURSOS];

    if (mercado_init(4, 4, 4) != 0) return 1;     // 4 ações, 4 contas, 4 traders
    if (log_init("teste_sup.log") != 0) return 1;

    Recurso din0 = {DINHEIRO, 0};   // dinheiro da conta 0
    Recurso tit1 = {TITULOS, 1};    // títulos da conta 1

    // ordem de compra do trader 0 no livro da ação 0, com a reserva feita
    Ordem o = { .id = 7, .trader_id = 0, .conta_id = 0, .acao_id = 0,
                .tipo = COMPRA, .quantidade = 10, .preco_limite = 500,
                .estado = PENDENTE };
    g_mercado.livros[0].compras[0] = o;
    g_mercado.livros[0].n_compras = 1;
    g_mercado.contas[0].saldo_reservado = 10 * 500;

    // deadlock: T0 detém o dinheiro e quer os títulos; T1 o inverso
    reg_detem(0, din0);
    reg_detem(1, tit1);
    reg_espera(0, tit1);
    reg_espera(1, din0);

    // lança o supervisor, deixa-o correr uns ciclos e termina-o
    pthread_t sup;
    pthread_create(&sup, NULL, supervisor_thread, NULL);
    sleep(1);
    g_mercado.a_correr = 0;
    pthread_join(sup, NULL);

    // verificações
    verifica("saldo_reservado libertado (0)",
             g_mercado.contas[0].saldo_reservado == 0);
    verifica("ordem retirada do livro (n_compras == 0)",
             g_mercado.livros[0].n_compras == 0);
    verifica("trader 0 notificado (abortado == true)",
             g_mercado.traders[0].abortado == true);
    verifica("ordem abortada = 7",
             g_mercado.traders[0].ordem_abortada_id == 7);
    verifica("trader 1 NÃO abortado",
             g_mercado.traders[1].abortado == false);

    reg_snapshot(aloc, ped);
    verifica("registo: T0 já não detém din0", aloc[0][0] == 0);
    verifica("registo: T0 já não espera tit1", ped[0][33] == 0);
    verifica("registo: T1 mantém tit1 (não foi abortado)", aloc[1][33] == 1);

    log_close();
    mercado_destroy();

    printf("\n%s (%d falhas)\n", falhas == 0 ? "TUDO OK" : "HÁ FALHAS", falhas);
    return falhas;
}