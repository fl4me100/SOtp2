#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>
#include "bolsa.h"

static FILE *g_log = NULL;   // log ainda não aberto, ficheiro privado (ninguém o mexe a partir de fora)
static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;  // protege g_log e a escrita no ficheiro
// inicializado estaticamente 

int log_init(const char *caminho) {
    // abre o ficheiro em modo append ("a"), para não apagar os logs antigos
    FILE *f = fopen(caminho, "a");
    // se falhar: 
    if (f == NULL){
        perror("log_init: fopen");
        return -1;
    }
    // atribui o ficheiro ao g_log dentro do mutex, para nenhuma thread ler o apontador a meio da atribuição 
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
    // obter a hora atual
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);

    // converte os segundos para data e hora legíveis 
    struct tm tm;
    localtime_r(&ts.tv_sec, &tm);
    
    // escreve o texto no array data
    char data[32];
    strftime(data, sizeof(data), "%Y-%m-%d %H:%M:%S", &tm); // sizeof impede que escreva para fora do array
    int ms = (int)(ts.tv_nsec / 1000000); // converte nanossegundos para milissegundos

    // lock do g_log_mutex
    pthread_mutex_lock(&g_log_mutex);
    if (g_log == NULL){
        pthread_mutex_unlock(&g_log_mutex);   // só uma thread escreve de cada vez 
        return;
    }

    fprintf(g_log, "[%s.%03d] [%s] ", data, ms, categoria); // escreve o cabeçalho

    // Mensagem formatada  
    va_list args; // guarda os argumentos variáveis
    va_start(args, fmt); // começa a ler logo a seguir ao último argumento fixo
    vfprintf(g_log, fmt, args);
    va_end(args); // termina a leitura


    fprintf(g_log, "\n");
    fflush(g_log);    // termina a linha e força a escrita no disco 

    pthread_mutex_unlock(&g_log_mutex);  // liberta o mutex para a prox thread poder escrever 
}