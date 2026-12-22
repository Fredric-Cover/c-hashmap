# Variables for compiler and flags
CC = gcc
CFLAGS = -std=c23 -Wall -Wextra -Werror -pedantic -Wshadow -Wconversion -g -O3

# Default target (runs when you just type 'make')
all: kv_store

# Link object files into the final executable
kv_store: main.o hashmap.o
	$(CC) $(CFLAGS) -o kv_store main.o hashmap.o

# Compile source files into object files
main.o: main.c
	$(CC) $(CFLAGS) -c main.c

hashmap.o: hashmap.c
	$(CC) $(CFLAGS) -c hashmap.c

# Remove compiled files
clean:
	rm -f *.o kv_store

# Tell make that 'all' and 'clean' are actions, not actual files
.PHONY: all clean
