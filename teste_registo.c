#include <stdio.h>
#include <string.h>
#include "bolsa.h"

// cópias do registo preenchidas por reg_snapshot 
static int aloc[MAX_THREADS_REG][MAX_RECURSOS];
static int ped[MAX_THREADS_REG][MAX_RECURSOS];

int main(void) {
    Recurso dinheiro_c0 = {DINHEIRO, 0};  // dinheiro da conta 0
    Recurso titulo_c1 = {TITULOS, 1};  // títulos da conta 1 

    /* cenário de deadlock: a thread 0 tem o dinheiro e quer os títulos, 
        a thread 1 tem os títulos e quer o dinheiro */
    reg_detem(0, dinheiro_c0);
    reg_detem(1, titulo_c1);
    reg_espera(0, titulo_c1);
    reg_espera(1, dinheiro_c0);

    // verificação: as quatro células escritas têm de estar a 1
    reg_snapshot(aloc, ped);
    printf("alocado[0][0]  = %d (esperado 1)\n", aloc[0][0]);
    printf("alocado[1][33] = %d (esperado 1)\n", aloc[1][33]);
    printf("pedido[0][33]  = %d (esperado 1)\n", ped[0][33]);
    printf("pedido[1][0]   = %d (esperado 1)\n", ped[1][0]);

    /* simula a resolução do deadlock: a thread 0 desiste de esperar 
        e a thread 1 liberta os títulos */
    reg_deixa_de_esperar(0, titulo_c1);
    reg_liberta(1, titulo_c1);

    // verificação: as duas células limpas têm de voltar a 0
    reg_snapshot(aloc, ped);
    printf("pedido[0][33]  = %d (esperado 0)\n", ped[0][33]);
    printf("alocado[1][33] = %d (esperado 0)\n", aloc[1][33]);
    return 0;
}