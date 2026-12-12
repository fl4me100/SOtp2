#include <stdio.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include "bolsa.h"

#define INTERVALO_MS 500   // de quanto em quanto tempo o supervisor verifica


// recebe as cópias aloc e ped (snapshot) e devolve em bloqueado[t] quem está em deadlock

static int detetar_deadlock(int aloc[MAX_THREADS_REG][MAX_RECURSOS],
                            int ped [MAX_THREADS_REG][MAX_RECURSOS],
                            int bloqueado[MAX_THREADS_REG]) {
    int work[MAX_RECURSOS];  // work[r] diz se o recurso r está, ou vai ficar livre
    int finish[MAX_THREADS_REG]; // finish[t] diz se a thread t consegue terminar 

    for (int r = 0; r < MAX_RECURSOS; r++) {
        work[r] = 1;   // para cada recurso assume que está livre 
        for (int t = 0; t < MAX_THREADS_REG; t++)
            if (aloc[t][r]) { work[r] = 0; break; } // se alguma thread o detém
    }

    
    for (int t = 0; t < MAX_THREADS_REG; t++) {
        finish[t] = 1;    // uma thread que não detém nada não bloqueia ninguém 
        for (int r = 0; r < MAX_RECURSOS; r++)
            if (aloc[t][r]) { finish[t] = 0; break; } // se detém algum recurso, ainda não se sabe se consegue terminar 
    }

    int mudou = 1; // 1 enquanto alguma thread conseguir terminar nesta volta 
    while (mudou) {
        mudou = 0;
        for (int t = 0; t < MAX_THREADS_REG; t++) {
            if (finish[t]) continue;  // salta as threads já resolvidas 

            
            int pode = 1; // se todos os recursos que t pede estão em work 
            for (int r = 0; r < MAX_RECURSOS; r++)
                if (ped[t][r] && !work[r]) { pode = 0; break; } // se pede um recurso ocupado, não avança 

            if (pode) {
                finish[t] = 1; // t consegue o que pede e termina
                for (int r = 0; r < MAX_RECURSOS; r++)
                    if (aloc[t][r]) work[r] = 1; // ao terminar, liberta o que detinha 
                mudou = 1; // progresso, volta a percorrer as threads 
            }
        }
    }
    int n = 0; // n threads bloqueadas 
    for (int t = 0; t < MAX_THREADS_REG; t++) {
        bloqueado[t] = !finish[t]; 
        n += bloqueado[t];
    }
    return n; // 0 = não há deadlock 
}

// qual dos traders bloqueados vai ser abortado 
static int escolher_vitima(int aloc[MAX_THREADS_REG][MAX_RECURSOS],
                           int ped [MAX_THREADS_REG][MAX_RECURSOS],
                           int bloqueado[MAX_THREADS_REG]) {
    static int ultima = -1;   // última vítima, para rodar

    for (int k = 1; k <= g_mercado.n_traders; k++) {
        int t = (ultima + k) % g_mercado.n_traders; 
        if (!bloqueado[t]) continue;
            for (int r = 0; r < MAX_RECURSOS; r++) {
                if (!aloc[t][r]) continue;                    // t não detém r

            for (int s = 0; s < MAX_THREADS_REG; s++)
                if (s != t && bloqueado[s] && ped[s][r]) {   // outra bloqueada pede r
                    ultima = t;                           
                    return t;
                }
            }
        
    }
        return -1; // nenhum trader serve 
}

// converte o n da coluna para o recurso 
static Recurso coluna_para_recurso(int col) {
    Recurso r;
    if (col < MAX_CONTAS)          { r.tipo = DINHEIRO; r.id = col; }
    else if (col < 2 * MAX_CONTAS) { r.tipo = TITULOS;  r.id = col - MAX_CONTAS; }
    else                           { r.tipo = LIVRO;    r.id = col - 2 * MAX_CONTAS; }
    return r;
}

// devolve à conta o que a ordem tinha reservado
static void libertar_reserva(const Ordem *o) {
    Conta *c = &g_mercado.contas[o->conta_id];

    pthread_mutex_lock(&c->mutex);
    if (o->tipo == COMPRA) {
        int64_t m = o->preco_limite * o->quantidade; // dinheiro que a conta tinha reservado
        c->saldo_reservado -= m;
        c->saldo += m;
    } 
    else {
        c->titulos_reservados[o->acao_id] -= o->quantidade;
        c->titulos[o->acao_id] += o->quantidade;
    }
    pthread_cond_broadcast(&c->cond);   // quem esperava saldo/títulos pode avançar
    pthread_mutex_unlock(&c->mutex);
}

// remove as ordens pendentes da vítima de uma lista e devolve as reservas 
static void abortar_ordens(Ordem *arr, int *n, int vitima, uint64_t *ordem_id) {
    int i = 0;
    while (i < *n) {
        if (arr[i].trader_id == vitima && arr[i].estado == PENDENTE) {
            libertar_reserva(&arr[i]);
            if (*ordem_id == 0)
                *ordem_id = arr[i].id;           // guarda a primeira ordem abortada
            memmove(&arr[i], &arr[i + 1], (*n - i - 1) * sizeof(Ordem));
            (*n)--;                              // não avança i: o seguinte ocupou esta posição
        } else {
            i++;
        }
    }
}

// tira as ordens, limpa o registo e avisa o trader 
static void rollback(int vitima,
                     int aloc[MAX_THREADS_REG][MAX_RECURSOS],
                     int ped [MAX_THREADS_REG][MAX_RECURSOS]) {
    Trader *t = &g_mercado.traders[vitima];
    uint64_t ordem_id = 0;

    // remover as ordens pendentes da vítima 
    for (int a = 0; a < g_mercado.n_acoes; a++) {
        OrderBook *l = &g_mercado.livros[a];
        pthread_mutex_lock(&l->mutex);                
        abortar_ordens(l->compras, &l->n_compras, vitima, &ordem_id);
        abortar_ordens(l->vendas,  &l->n_vendas,  vitima, &ordem_id);
        pthread_cond_broadcast(&l->cond);
        pthread_mutex_unlock(&l->mutex);
    }
    
     // se não havia nada a abortar, o deadlock já se tinha resolvido sozinho
    if (ordem_id == 0) {
        log_evento(LOG_DEADLOCK, "trader %d sem ordens pendentes, nada a abortar", vitima);
        return;
    }

    // limpar o registo da vítima
    for (int c = 0; c < MAX_RECURSOS; c++) {
        if (aloc[vitima][c]) reg_liberta(vitima, coluna_para_recurso(c));
        if (ped[vitima][c])  reg_deixa_de_esperar(vitima, coluna_para_recurso(c));
    }

    // notificar o trader 
    pthread_mutex_lock(&t->notif_mutex);
    t->abortado = true; // o trader lê esta flag depois de submeter a ordem
    t->ordem_abortada_id = ordem_id;
    pthread_cond_signal(&t->notif_cond);
    pthread_mutex_unlock(&t->notif_mutex);

    // log sem nenhum mutex trancado
    log_evento(LOG_DEADLOCK, "deadlock resolvido: trader %d abortado, ordem %lu",
               vitima, (unsigned long)ordem_id);
}

// thread supervisora: deteta e resolve deadlocks periodicamente
void *supervisor_thread(void *arg) {
    (void)arg;   // não usamos o argumento

    static int aloc[MAX_THREADS_REG][MAX_RECURSOS];
    static int ped [MAX_THREADS_REG][MAX_RECURSOS];
    int bloqueado[MAX_THREADS_REG];

    while (g_mercado.a_correr) {
        reg_snapshot(aloc, ped);  // fotografia do registo; analisa-se a cópia

        if (detetar_deadlock(aloc, ped, bloqueado) > 0) {  // threads bloqueadas 
            int v = escolher_vitima(aloc, ped, bloqueado);
            if (v >= 0)
                rollback(v, aloc, ped);
        }

        struct timespec ts = { INTERVALO_MS / 1000, (INTERVALO_MS % 1000) * 1000000L };
        nanosleep(&ts, NULL); // pausa entre verificações
    }
    return NULL;
}

