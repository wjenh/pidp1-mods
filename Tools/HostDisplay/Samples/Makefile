# Builds the sample programs against the library in the directory above.
# They are c1's samples with what the host needs added, and dual, which is an am1 demo in C.
# All of them also compile with c1.

CC = gcc
CFLAGS = -O2 -Wall -Wno-unknown-pragmas -I../include
LIB = ../libpdp1display.a
PROGRAMS = drawLines findAndFollow bounce dual

all: $(PROGRAMS)

%: %.c $(LIB)
	$(CC) $(CFLAGS) $< -o $@ $(LIB) -lm -lpthread

clean:
	rm -f $(PROGRAMS)

.PHONY: all clean
