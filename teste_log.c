#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include "bolsa.h"

#define N_THREADS 8  // threads a escrever simultaneamente
#define N_LINHAS  200 // linhas por thread


// cada thread escreve N_LINHAS linhas seguidas no log
static void *escreve(void *arg) {
    int id = *(int *)arg; // número da thread
    for (int i = 0; i < N_LINHAS; i++)
        log_evento("TESTE", "thread %d, linha %d", id, i);
    return NULL;
}

int main(void) {
    if (log_init("teste.log") != 0)
        return 1;

    pthread_t t[N_THREADS];
    int ids[N_THREADS];  // um id por thread

    // cria as threads 
    for (int i = 0; i < N_THREADS; i++) {
        ids[i] = i;
        pthread_create(&t[i], NULL, escreve, &ids[i]);
    }
    // espera por todas antes de fechar o log 
    for (int i = 0; i < N_THREADS; i++)
        pthread_join(t[i], NULL);

    log_close();
    return 0;
}