# Simple makefile

CC := g++ -std=c++20 -O3

.DEFAULT_GOAL := main.cpp

main.cpp:
	mkdir -p bin
	$(CC) -o ./bin/main ./src/main.cpp
