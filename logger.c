#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>
#include "bolsa.h"

static FILE *g_log = NULL;   // log ainda não aberto 
static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;  // protege g_log e a escrita no ficheiro
// inicializado estaticamente 

int log_init(const char *caminho) {
    // abre o ficheiro em modo append ("a")
    FILE *f = fopen(caminho, "a");
    // se falhar: 
    if (f == NULL){
        perror("log_init: fopen");
        return -1;
    }
    // atribui o ficheiro a g_log dentro do mutex 
    pthread_mutex_lock(&g_log_mutex);
    g_log = f;
    pthread_mutex_unlock(&g_log_mutex);

    return 0; 
}
void log_close(void) {
    // tranca o mutex: garante que nenhuma thread está a meio de uma escrita 
    pthread_mutex_lock(&g_log_mutex);
    // evita fechar duas vezes 
    if (g_log != NULL){
        fclose(g_log);
        g_log = NULL;
    }
    pthread_mutex_unlock(&g_log_mutex);
}

void log_evento(const char *categoria, const char *fmt, ...) {
    // 1. obter a hora: clock_gettime(CLOCK_REALTIME, &ts)
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);

    // 2. converter para data legível: localtime_r(&ts.tv_sec, &tm)
    //    e formatar com strftime -> "2026-12-02 11:56:03"
    //    os milissegundos vêm de ts.tv_nsec / 1000000
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);

    char data[32];
    strftime(data, sizeof(data), "%Y-%m-%d %H:%M:%S", &tm);
    int ms = (int)(ts.tv_nsec / 1000000);

    // 3. lock do g_log_mutex
    pthread_mutex_lock(&g_log_mutex);
    if (g_log == NULL){
        pthread_mutex_unlock(&g_log_mutex);   // só uma thread escreve de cada vez 
        return;
    }

    // 4. fprintf do cabeçalho: [data.ms] [CATEGORIA]
    fprintf(g_log, "[%s.%03d] [%s] ", data, ms, categoria);

    // Mensagem formatada  
    va_list args;
    va_start(args, fmt);
    vfprintf(g_log, fmt, args);
    va_end(args);

    // 6. fprintf("\n"), fflush(g_log)
    fprintf(g_log, "\n");
    fflush(g_log);    // termina a linha e força a escrita no disco 

    // 7. unlock
    pthread_mutex_unlock(&g_log_mutex);  // liberta o mutex para a prox thread poder escrever 
}