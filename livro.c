#include <stdio.h>
#include <stdbool.h>
#include <errno.h>
#include <time.h>
#include "bolsa.h"

#define TEMPO_ESPERA 1 // segundos

// procura a ordem com este id na lista e devolve o índice
static int indice_na_lista(const Ordem lista[], int n, uint64_t id) {
    for (int i = 0; i < n; i++) {
        if (lista[i].id == id) return i;
    }
    return -1;
}

// tenta reservar dinheiro na conta; se nao ha saldo, espera (com limite de tempo) que alguem liberte
static bool reservar_dinheiro(Conta *c, int64_t montante) {
    bool ok = false;

    struct timespec limite;
    clock_gettime(CLOCK_REALTIME, &limite);
    limite.tv_sec += TEMPO_ESPERA; // hora a que a espera acaba

    pthread_mutex_lock(&c->mutex);
    if (c->saldo < montante) {
        log_evento(LOG_BLOQUEIO, "conta %d a esperar saldo", c->id);
    }
    while (c->saldo < montante && g_mercado.a_correr) {
        if (pthread_cond_timedwait(&c->cond, &c->mutex, &limite) == ETIMEDOUT) {
            break;
        }
    }
    // volta a verificar, porque o saldo pode ter chegado mesmo antes do timeout
    if (c->saldo >= montante) {
        c->saldo -= montante;
        c->saldo_reservado += montante;
        ok = true;
    }
    pthread_mutex_unlock(&c->mutex);
    return ok;
}

// tenta reservar titulos na conta; se nao ha titulos, espera (com limite de tempo) que alguem liberte
static bool reservar_titulos(Conta *c, int acao_id, int qtd) {
    bool ok = false;

    struct timespec limite;
    clock_gettime(CLOCK_REALTIME, &limite);
    limite.tv_sec += TEMPO_ESPERA;

    pthread_mutex_lock(&c->mutex);
    if (c->titulos[acao_id] < qtd) {
        log_evento(LOG_BLOQUEIO, "conta %d a esperar titulos", c->id);
    }
    while (c->titulos[acao_id] < qtd && g_mercado.a_correr) {
        if (pthread_cond_timedwait(&c->cond, &c->mutex, &limite) == ETIMEDOUT) {
            break;
        }
    }
    if (c->titulos[acao_id] >= qtd) {
        c->titulos[acao_id] -= qtd;
        c->titulos_reservados[acao_id] += qtd;
        ok = true;
    }
    pthread_mutex_unlock(&c->mutex);
    return ok;
}

// liberta dinheiro previamente reservado
static void libertar_dinheiro(Conta *c, int64_t montante) {
    pthread_mutex_lock(&c->mutex);
    c->saldo_reservado -= montante;
    c->saldo += montante;
    pthread_cond_broadcast(&c->cond);
    pthread_mutex_unlock(&c->mutex);
}

// liberta títulos previamente reservados
static void libertar_titulos(Conta *c, int acao_id, int qtd) {
    pthread_mutex_lock(&c->mutex);
    c->titulos_reservados[acao_id] -= qtd;
    c->titulos[acao_id] += qtd;
    pthread_cond_broadcast(&c->cond);
    pthread_mutex_unlock(&c->mutex);
}

// remove a ordem no índice idx e compacta o array
static void remover_ordem(Ordem lista[], int *n, int idx) {
    for (int i = idx; i < (*n) - 1; i++) {
        lista[i] = lista[i + 1];
    }
    (*n)--;
}

// devolve o índice da compra com maior preco_limite (ou -1 se vazio)
static int encontrar_melhor_compra(const OrderBook *livro) {
    if (livro->n_compras == 0) return -1;
    int melhor = 0;
    for (int i = 1; i < livro->n_compras; i++) {
        if (livro->compras[i].preco_limite > livro->compras[melhor].preco_limite) {
            melhor = i;
        }
    }
    return melhor;
}

// devolve o índice da venda com menor preco_limite (ou -1 se vazio)
static int encontrar_melhor_venda(const OrderBook *livro) {
    if (livro->n_vendas == 0) return -1;
    int melhor = 0;
    for (int i = 1; i < livro->n_vendas; i++) {
        if (livro->vendas[i].preco_limite < livro->vendas[melhor].preco_limite) {
            melhor = i;
        }
    }
    return melhor;
}

// tenta cruzar ordens de compra e venda compativeis no livro
static void emparelhar(OrderBook *livro) {
    while (livro->n_compras > 0 && livro->n_vendas > 0) {
        // procura a compra mais cara e a venda mais barata
        int idx_c = encontrar_melhor_compra(livro);
        int idx_v = encontrar_melhor_venda(livro);

        // guarda apontadores para as duas ordens
        Ordem *compra = &livro->compras[idx_c];
        Ordem *venda  = &livro->vendas[idx_v];

        // se o comprador oferece menos do que o vendedor pede, nao ha negocio
        if (compra->preco_limite < venda->preco_limite) {
            break;
        }

        // a quantidade negociada é definida pela ordem mais pequena
        int qtd;
        if (compra->quantidade < venda->quantidade) {
            qtd = compra->quantidade;
        } else {
            qtd = venda->quantidade;
        }

        // define o preco do negocio pelo valor da venda e atualiza o ultimo preco da acao
        int64_t preco = venda->preco_limite;
        livro->ultimo_preco = preco;

        // preenche os dados da transacao com um id novo
        Transacao tx = {
            .id              = mercado_novo_id(),
            .ordem_compra_id = compra->id,
            .ordem_venda_id  = venda->id,
            .conta_compra_id = compra->conta_id,
            .conta_venda_id  = venda->conta_id,
            .acao_id         = livro->acao_id,
            .quantidade      = qtd,
            .preco           = preco
        };

        // envia a transacao para a clearing house tratar das transferencias
        clearing_submeter(&tx);

        // escreve o registo do negocio no ficheiro de log
        log_evento("MATCH", "Tx %lu: acao=%d qtd=%d preco=%ld (compra=%lu, venda=%lu)",
                   tx.id, tx.acao_id, tx.quantidade, tx.preco, tx.ordem_compra_id, tx.ordem_venda_id);

        // se o comprador pagou menos do que o seu limite, devolve o dinheiro reservado a mais
        if (preco < compra->preco_limite) {
            int64_t diferenca = (compra->preco_limite - preco) * qtd;
            libertar_dinheiro(&g_mercado.contas[compra->conta_id], diferenca);
        }

        // desconta a quantidade negociada nas duas ordens
        compra->quantidade -= qtd;
        venda->quantidade  -= qtd;

        // se a ordem de compra ficou a zero, marca como executada e tira do livro
        if (compra->quantidade == 0) {
            compra->estado = EXECUTADA;
            log_evento("ORDEM", "Ordem %lu executada", compra->id);
            remover_ordem(livro->compras, &livro->n_compras, idx_c);
        }

        // se a ordem de venda ficou a zero, marca como executada e tira do livro
        if (venda->quantidade == 0) {
            venda->estado = EXECUTADA;
            log_evento("ORDEM", "Ordem %lu executada", venda->id);
            remover_ordem(livro->vendas, &livro->n_vendas, idx_v);
        }
    }
}

// uma compra espera os TITULOS das contas com vendas, uma venda espera o DINHEIRO das contas com compras
static void registar_espera_contrapartes(const OrderBook *livro, const Ordem *o, bool reg[MAX_CONTAS]) {
    TipoRecurso tr = (o->tipo == COMPRA) ? TITULOS : DINHEIRO;
    const Ordem *contra = (o->tipo == COMPRA) ? livro->vendas : livro->compras;
    int n = (o->tipo == COMPRA) ? livro->n_vendas : livro->n_compras;
    for (int i = 0; i < n; i++) {
        int c = contra[i].conta_id;
        if (!reg[c]) {
            reg_espera(o->trader_id, (Recurso){ tr, c });
            reg[c] = true;
        }
    }
}

static void limpar_espera_contrapartes(const Ordem *o, bool reg[MAX_CONTAS]) {
    TipoRecurso tr = (o->tipo == COMPRA) ? TITULOS : DINHEIRO;
    for (int c = 0; c < MAX_CONTAS; c++) {
        if (reg[c]) {
            reg_deixa_de_esperar(o->trader_id, (Recurso){ tr, c });
            reg[c] = false;
        }
    }
}

int livro_submeter_ordem(Ordem *o) {
    if (!o || o->acao_id < 0 || o->acao_id >= g_mercado.n_acoes ||
        o->conta_id < 0 || o->conta_id >= g_mercado.n_contas ||
        o->quantidade <= 0 || o->preco_limite <= 0) {
        if (o) {
            o->estado = REJEITADA;
            log_evento(LOG_REJEITADA, "Ordem %lu rejeitada: parametros invalidos", o->id);
        }
        return -1;
    }

    Conta *conta = &g_mercado.contas[o->conta_id];
    OrderBook *livro = &g_mercado.livros[o->acao_id];

    // recurso que esta ordem vai reter: dinheiro (compra) ou titulos (venda) da conta
    Recurso retido = { (o->tipo == COMPRA) ? DINHEIRO : TITULOS, o->conta_id };

    // reservar fundos ou títulos na conta antes de entrar no livro
    bool reservado = false;
    if (o->tipo == COMPRA) {
        int64_t montante = (int64_t)o->quantidade * o->preco_limite;
        reservado = reservar_dinheiro(conta, montante);
    } else {
        reservado = reservar_titulos(conta, o->acao_id, o->quantidade);
    }

    if (!reservado) {
        o->estado = REJEITADA;
        log_evento(LOG_REJEITADA, "Ordem %lu rejeitada: sem recursos na conta %d apos o tempo de espera", o->id, o->conta_id);
        return -1;
    }

    reg_detem(o->trader_id, retido); // o trader ficou com o recurso reservado

    // inserir no livro e tentar emparelhar
    pthread_mutex_lock(&livro->mutex);

    bool cheio = (o->tipo == COMPRA && livro->n_compras >= MAX_ORDENS_LIVRO) || (o->tipo == VENDA  && livro->n_vendas  >= MAX_ORDENS_LIVRO);

    if (cheio) {
        pthread_mutex_unlock(&livro->mutex);
        if (o->tipo == COMPRA) {
            libertar_dinheiro(conta, o->preco_limite * o->quantidade);
        } else {
            libertar_titulos(conta, o->acao_id, o->quantidade);
        }
        reg_liberta(o->trader_id, retido);
        o->estado = REJEITADA;
        log_evento(LOG_REJEITADA, "Ordem %lu rejeitada: livro %d cheio", o->id, o->acao_id);
        return -1;
    }

    o->estado = PENDENTE;
    if (o->tipo == COMPRA) {
        livro->compras[livro->n_compras++] = *o;
    } else {
        livro->vendas[livro->n_vendas++] = *o;
    }

    uint64_t id = o->id;
    TipoOrdem tipo = o->tipo;

    emparelhar(livro);
    pthread_cond_broadcast(&livro->cond); // o livro mudou, acorda quem estava a espera

    struct timespec limite;
    clock_gettime(CLOCK_REALTIME, &limite); // hora atual
    limite.tv_sec += TEMPO_ESPERA; // soma o segundo de espera maximo ao tempo atual

    // escolhe a lista certa de acordo com o tipo (compra ou venda)
    Ordem *lista = (tipo == VENDA) ? livro->vendas : livro->compras;
    int *n = (tipo == VENDA) ? &livro->n_vendas : &livro->n_compras;

    // se a ordem ainda esta no livro, espera (sem espera ativa)
    bool esperando[MAX_CONTAS] = { false };
    while (g_mercado.a_correr && indice_na_lista(lista, *n, id) >= 0) {
        limpar_espera_contrapartes(o, esperando);
        registar_espera_contrapartes(livro, o, esperando);
        if (pthread_cond_timedwait(&livro->cond, &livro->mutex, &limite) == ETIMEDOUT) {
            break;
        }
    }
    limpar_espera_contrapartes(o, esperando);

    // se ainda esta no livro (timeout ou fim do programa), cancela e devolve a reserva
    int idx = indice_na_lista(lista, *n, id);
    if (idx >= 0) {
        int restante = lista[idx].quantidade;
        remover_ordem(lista, n, idx);
        if (tipo == COMPRA) {
            libertar_dinheiro(conta, (int64_t)restante * o->preco_limite);
        } else {
            libertar_titulos(conta, o->acao_id, restante);
        }
        o->estado = REJEITADA;
        log_evento(LOG_REJEITADA, "Ordem %lu expirada (restavam %d)", (unsigned long)id, restante);
    }

    pthread_mutex_unlock(&livro->mutex);

    // a ordem ja nao esta no livro (executada ou expirada): o trader larga o recurso
    reg_liberta(o->trader_id, retido);
    return 0; // correu como esperado
}