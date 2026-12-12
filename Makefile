CC      = gcc
CFLAGS  = -Wall -Wextra -pthread -g

# ficheiros do programa
SRC_COMUM = mercado.c livro.c trader.c logger.c registo.c supervisor.c
# usa o clearing.c se existir; senao usa as versoes provisorias do stubs.c
CLEARING  = $(if $(wildcard clearing.c),clearing.c,stubs.c)
SRC       = main.c $(SRC_COMUM) $(CLEARING)

.PHONY: all tsan test clean

all: bolsa

bolsa: $(SRC) bolsa.h
	$(CC) $(CFLAGS) $(SRC) -o $@

# versao com ThreadSanitizer (deteta race conditions)
tsan: $(SRC) bolsa.h
	$(CC) $(CFLAGS) -fsanitize=thread $(SRC) -o bolsa_tsan

# testes unitarios dos modulos
teste_log: teste_log.c logger.c bolsa.h
	$(CC) $(CFLAGS) teste_log.c logger.c -o $@

teste_registo: teste_registo.c registo.c bolsa.h
	$(CC) $(CFLAGS) teste_registo.c registo.c -o $@

teste_supervisor: teste_supervisor.c supervisor.c registo.c logger.c mercado.c bolsa.h
	$(CC) $(CFLAGS) teste_supervisor.c supervisor.c registo.c logger.c mercado.c -o $@

teste_clearing: teste_clearing.c clearing.c registo.c logger.c mercado.c bolsa.h
	$(CC) $(CFLAGS) teste_clearing.c clearing.c registo.c logger.c mercado.c -o $@

teste_deadlock: teste_deadlock.c supervisor.c registo.c logger.c mercado.c bolsa.h
	$(CC) $(CFLAGS) teste_deadlock.c supervisor.c registo.c logger.c mercado.c -o $@

# testes: unitarios + simulacoes com varias cargas (cada uma verifica a conservacao)
test: bolsa teste_log teste_registo teste_supervisor teste_clearing teste_deadlock
	./teste_log
	./teste_registo
	./teste_supervisor
	./teste_clearing
	./teste_deadlock
	@echo "--- simulacao normal"
	./bolsa 8 4 3 4
	@echo "--- alta concorrencia: muitos traders, poucas contas e acoes"
	./bolsa 32 2 2 5
	@echo "--- um so livro e uma so conta"
	./bolsa 16 1 1 4

clean:
	rm -f bolsa bolsa_tsan teste_log teste_registo teste_supervisor teste_clearing teste_deadlock *.log