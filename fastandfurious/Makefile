CC     = gcc
CFLAGS = -std=c99 -Wall -Wextra -g \
         -I include \
         $(shell pkg-config --cflags raylib) \
         $(shell pkg-config --cflags sqlite3)
LIBS   = $(shell pkg-config --libs raylib) \
         $(shell pkg-config --libs sqlite3) \
         -lm

SRC    = $(wildcard src/*.c)
OBJ    = $(SRC:.c=.o)
BIN    = velocidade_furiosa

.PHONY: all run clean

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(OBJ) -o $(BIN) $(LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

run: all
	./$(BIN)

clean:
	rm -f src/*.o $(BIN)