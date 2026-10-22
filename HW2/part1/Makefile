CC := gcc
CFLAGS := -O3 -mavx2 -mfma -Wall -pthread

pi.out: pi.c 
	$(CC) $(CFLAGS) pi.c -o pi.out

.PHONY: clean
clean:
	rm -f pi.out

		