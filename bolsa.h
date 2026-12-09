#ifndef BOLSA_H
#define BOLSA_H

#include <pthread.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>

#define MAX_ACOES        8
#define MAX_CONTAS       32
#define MAX_TRADERS      32
#define MAX_ORDENS_LIVRO 256    

/* 
ORDEM  DE LOCKS                   
1 - order books, por id de ação crescente                          
2 - contas, por id de conta crescente                              
3 - mutex do registo de recursos e mutex do logger                     
*/

typedef enum { COMPRA, VENDA } TipoOrdem;
typedef enum { PENDENTE, EXECUTADA, REJEITADA, ABORTADA } EstadoOrdem;

typedef struct {
    uint64_t    id;
    int         trader_id;
    int         conta_id;
    int         acao_id;
    TipoOrdem   tipo; //compra ou vende
    int         quantidade;
    int64_t     preco_limite; // em centimos para nao haver arredondamentos
    EstadoOrdem estado; // pendente, executada, rejeitada ou abortada (pelo deadlock)
} Ordem;

typedef struct {
    int             id;
    pthread_mutex_t mutex; // protege campos abaixo
    pthread_cond_t  cond; // onde as threads esperam que o saldo ou os títulos mudem
    int64_t         saldo;
    int64_t         saldo_reservado; // dinheiro que já tem finalidade
    int             titulos[MAX_ACOES]; 
    int             titulos_reservados[MAX_ACOES]; // titulos que já têm finalidade
} Conta;

typedef struct {
    int             acao_id;
    pthread_mutex_t mutex;
    pthread_cond_t  cond;
    int64_t         ultimo_preco; // preço da última transação desta ação (cêntimos)
    Ordem           compras[MAX_ORDENS_LIVRO];
    int             n_compras;
    Ordem           vendas[MAX_ORDENS_LIVRO];
    int             n_vendas;
} OrderBook;

typedef struct {
    int             id;
    pthread_t       thread;
    int             conta_id;
    // os mutexes aqui servem para o supervisor "acordar" o trader se ele estiver a dormir ou tenha sido abortado
    pthread_mutex_t notif_mutex;
    pthread_cond_t  notif_cond;
    bool            abortado; //uma flag que o supervisor põe a true quando cancela uma ordem deste trader por deadlock
    uint64_t        ordem_abortada_id;
} Trader;

typedef struct {
    uint64_t id;
    uint64_t ordem_compra_id, ordem_venda_id;
    int      conta_compra_id, conta_venda_id;
    int      acao_id;
    int      quantidade;
    int64_t  preco;
} Transacao;

typedef struct {
    OrderBook       livros[MAX_ACOES];
    int             n_acoes;
    Conta           contas[MAX_CONTAS];
    int             n_contas;
    Trader          traders[MAX_TRADERS];
    int             n_traders;
    _Atomic int    a_correr; // quando for 0 todas as threads terminam 
    pthread_mutex_t id_mutex;
    uint64_t proximo_id; // contador para ids de ordens e transações 
} Mercado;

extern Mercado g_mercado; // definida uma única vez em mercado.c


typedef enum { DINHEIRO, TITULOS, LIVRO } TipoRecurso;
typedef struct { TipoRecurso tipo; int id;} Recurso; // id = conta_id ou acao_id, conforme o tipo

/* IDs de thread no registo de recursos */
#define CLEARING_ID      MAX_TRADERS          // 32
#define SUPERVISOR_ID    (MAX_TRADERS + 1)    // 33 
#define MAX_THREADS_REG  (MAX_TRADERS + 2)    // nº de linhas das matrizes do registo 

void reg_detem(int thread_id, Recurso r); // a thread ficou com o recurso
void reg_liberta(int thread_id, Recurso r); // a thread largou o recurso
void reg_espera(int thread_id, Recurso r); // a thread ficou bloqueada à espera do recurso
void reg_deixa_de_esperar(int thread_id, Recurso r); // a thread já não espera pelo recurso


#define MAX_RECURSOS (2 * MAX_CONTAS + MAX_ACOES)  // nº de colunas das matrizes do registo: dinhei e títulos de cada conta mais o livro de cada ação

void reg_snapshot(int aloc[MAX_THREADS_REG][MAX_RECURSOS], int ped [MAX_THREADS_REG][MAX_RECURSOS]); // copia as matrizes do registo para aloc e ped


int mercado_init(int n_acoes, int n_contas, int n_traders); // faz setup do mercado
void mercado_destroy(void); // elimina o mercado
uint64_t mercado_novo_id(void); // atribui o id automaticamente ao mercado
int livro_submeter_ordem(Ordem *o);   // mete a ordem no livro e tenta arranjar correspondência. 0 aceite, -1 rejeitada 
void *trader_thread(void *arg);         // o ciclo de cada trader (arg = Trader*)

/* Categorias do log */
#define LOG_TRANSACAO "TRANSACAO"   // transação executada com sucesso
#define LOG_REJEITADA "REJEITADA"   // ordem rejeitada
#define LOG_BLOQUEIO  "BLOQUEIO"    // bloqueio temporário (thread à espera)
#define LOG_DEADLOCK  "DEADLOCK"    // deadlock detetado e resolvido

int log_init(const char *caminho); // abre o ficheiro de log
void log_close(void);
void log_evento(const char *categoria, const char *fmt, ...); // escreve uma linha com timestamp

void clearing_submeter(const Transacao *tx);  // entrega uma transação já emparelhada à clearing house
void *clearing_thread(void *arg); // a thread da clearing house
void *supervisor_thread(void *arg); // a thread de monitorização

#endif