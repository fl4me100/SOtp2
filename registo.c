#include <stdio.h>
#include <pthread.h>
#include "bolsa.h"
#include <string.h>

/* matrizes de tamanho fixo
linha = thread
coluna = recurso
*/
static int alocado[MAX_THREADS_REG][MAX_RECURSOS];
static int pedido [MAX_THREADS_REG][MAX_RECURSOS];

// inicializar o mutex, para proteger as duas matrizes
static pthread_mutex_t g_reg_mutex = PTHREAD_MUTEX_INITIALIZER;

// converte o recurso (tipo, id) num indice de coluna; -1 se invalido 
static int indice(Recurso r) {
    switch (r.tipo) {
        case DINHEIRO: if (r.id >= 0 && r.id < MAX_CONTAS) return r.id;                  break;
        case TITULOS:  if (r.id >= 0 && r.id < MAX_CONTAS) return MAX_CONTAS + r.id;     break;
        case LIVRO:    if (r.id >= 0 && r.id < MAX_ACOES)  return 2 * MAX_CONTAS + r.id; break;
    }
    return -1;
}

static int thread_valida(int t) {
    return t >= 0 && t < MAX_THREADS_REG;  // devolve 1 se t for uma linha válida
}

void reg_detem(int thread_id, Recurso r) {
    int i = indice(r);  // calcula a coluna do recurso
    if (!thread_valida(thread_id) || i < 0) return;  // se a thread ou o recurso for inválido, sai
    pthread_mutex_lock(&g_reg_mutex);  // tranca o mutex
    alocado[thread_id][i] = 1;  // a thread x detem recurso y 
    pthread_mutex_unlock(&g_reg_mutex); // destranca
}

void reg_liberta(int thread_id, Recurso r) {
    int i = indice(r);
    if (!thread_valida(thread_id) || i < 0) return;
    pthread_mutex_lock(&g_reg_mutex);
    alocado[thread_id][i] = 0;  // a thread x deixou de deter o recurso y 
    pthread_mutex_unlock(&g_reg_mutex);
}

void reg_espera(int thread_id, Recurso r) {
    int i = indice(r);
    if (!thread_valida(thread_id) || i < 0) return;
    pthread_mutex_lock(&g_reg_mutex);
    pedido[thread_id][i] = 1;  // a thread x espera o recurso y
    pthread_mutex_unlock(&g_reg_mutex);
}

void reg_deixa_de_esperar(int thread_id, Recurso r) {
    int i = indice(r);
    if (!thread_valida(thread_id) || i < 0) return;
    pthread_mutex_lock(&g_reg_mutex);
    pedido[thread_id][i] = 0; // a thread x já não espera o recurso y 
    pthread_mutex_unlock(&g_reg_mutex);
}

void reg_snapshot(int aloc[MAX_THREADS_REG][MAX_RECURSOS], int ped [MAX_THREADS_REG][MAX_RECURSOS]) {
    pthread_mutex_lock(&g_reg_mutex); // tranca as matrizes originais para serem copiadas
    // copia as matrizes inteiras
    memcpy(aloc, alocado, sizeof(alocado)); 
    memcpy(ped,  pedido,  sizeof(pedido));
    pthread_mutex_unlock(&g_reg_mutex); // liberta o registo
}