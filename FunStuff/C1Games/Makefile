CC = c1
CFLAGS = -O

# Find all .c files and strip the .c extension for target names
SRCS = $(wildcard *.c)
BINS = $(SRCS:.c=.rim)

all: $(BINS)
	cd Fortune; make
	cd Hangman; make
	cd SuperStarTrek; make
	cd Rogue; make

# Pattern rule to compile each .c file into an executable
%.rim: %.c
	$(CC) $(CFLAGS) $<

clean:
	-rm -f *.am1 *.rim *.ovl >/dev/null 2>&1
	cd Fortune; make clean
	cd Hangman; make clean
	cd SuperStarTrek; make clean
	cd Rogue; make clean
