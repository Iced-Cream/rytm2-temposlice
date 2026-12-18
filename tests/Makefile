# Host tests: the slice arithmetic and DETECT, built with the host compiler.
CC ?= cc
host_test: host_test.c ../src/slice.c ../src/detect.c ../src/euclid.c ../src/slice.h ../src/detect.h ../src/euclid.h ../src/tempo_weights.h
	$(CC) -O2 -Wall -Wextra -Werror -I../src -o $@ host_test.c ../src/slice.c ../src/detect.c ../src/euclid.c -lm
test: host_test
	./host_test
.PHONY: test
