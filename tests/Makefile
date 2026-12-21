# Host tests, built with the host compiler: the slice arithmetic and DETECT
# (host_test), and the slice table with smpl-machines' tempo table and the
# 1.0 migration (table_test; core and smpl-machines calls are stand-ins in
# stub/).
CC ?= cc
CFLAGS_HOST = -O2 -Wall -Wextra -Werror -I../src
host_test: host_test.c ../src/slice.c ../src/detect.c ../src/euclid.c ../src/slice.h ../src/detect.h ../src/euclid.h ../src/tempo_weights.h
	$(CC) $(CFLAGS_HOST) -o $@ host_test.c ../src/slice.c ../src/detect.c ../src/euclid.c -lm
table_test: table_test.c ../src/table.c ../src/slice.c ../src/temposlice.h ../src/slice.h stub/analog-rytm-mk2/*.h
	$(CC) $(CFLAGS_HOST) -Istub -o $@ table_test.c ../src/table.c ../src/slice.c -lm
test: host_test table_test
	./host_test
	./table_test
.PHONY: test
