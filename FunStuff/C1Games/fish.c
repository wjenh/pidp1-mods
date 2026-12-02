/*
 * The card game Go Fish.
 * When asked for a card, enter 2-10, j, k, q, a and a return in lower or upper case.
 * An empty line prints the current state.
 * 'quit' exits the game.
 *
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <ctype.h>

#define	RANKS		13
#define	HANDSIZE	7
#define	CARDS		4

#define	USER		1
#define	COMPUTER	0
#define	OTHER(a)	(1 - (a))

static const char *cards[] = {
	"A", "2", "3", "4", "5", "6", "7",
	"8", "9", "10", "J", "Q", "K", NULL,
};
#define	PRC(card)	printf(" %s", cards[card])

static int asked[RANKS], comphand[RANKS], deck[RANKS];
static int userasked[RANKS], userhand[RANKS];

extern char **environ;

static void chkwinner(int, int *);
static int compmove(void);
static int countbooks(int *);
static int countcards(int *);
static int drawcard(int, int *);
static int gofish(int, int, int *);
static void goodmove(int, int, int *, int *);
static void init(void);
static int nrandom(int);
static void printhand(int *);
static void printplayer(int);
static int usermove(void);

int
main(int argc, char **argv)
{
int ch, move;

	srand( (unsigned int)clock() );
	init();

	if( nrandom(2) == 1 )
    {
		printplayer(COMPUTER);
		printf("get to start.\n");
		goto istart;
	}
	printplayer(USER);
	printf("get to start.\n");

	for(;;)
    {
		move = usermove();
		if(!comphand[move])
        {
			if(gofish(move, USER, userhand))
				continue;
		}
        else
        {
			goodmove(USER, move, userhand, comphand);
			continue;
		}

istart:	for(;;)
        {
			move = compmove();
			if(!userhand[move])
            {
				if(!gofish(move, COMPUTER, comphand))
                {
					break;
                }
			}
            else
            {
				goodmove(COMPUTER, move, comphand, userhand);
            }
		}
	}

	return(EXIT_FAILURE);
}

static int
usermove(void)
{
int n;
const char **p;
char *cP;
char buf[256];

	printf("\nYour hand is:");
	printhand(userhand);

	for(;;)
    {
		printf("You ask me for: ");
		fflush(stdout);
		if(fgets(buf, sizeof(buf), stdin) == NULL)
        {
			exit(0);
        }

		if(buf[0] == '\0')
        {
			continue;
        }

		if(buf[0] == '\n')
        {
			printf("%d cards in my hand, %d in the pool.\n",
			    countcards(comphand), countcards(deck));
			printf("My books:");
			countbooks(comphand);
			continue;
		}
		buf[strlen(buf) - 1] = '\0';

		if(!strcmp(buf, "quit"))
        {
			exit(0);
        }

        for( cP = buf; *cP; ++cP )
        {
            *cP = toupper(*cP);
        }

		for(p = cards; *p; ++p)
        {
			if( !strcmp(*p,buf) )
            {
				break;
            }
        }

		if(!*p)
        {
			printf("I don't understand!\n");
			continue;
		}
		n = p - cards;
		if(userhand[n] <= 3 && userhand[n])
        {
			userasked[n] = 1;
			return(n);
		}

		if(userhand[n] == 4)
        {
			printf("You already have all of those.\n");
			continue;
		}

		if(nrandom(3) == 1)
        {
			printf("You don't have any of those!\n");
        }
		else
        {
			printf("You don't have any %s's!\n", cards[n]);
        }

		if(nrandom(4) == 1)
        {
			printf("No cheating!\n");
        }
		printf("Guess again.\n");
	}
}

static int
compmove(void)
{
static int lmove;

    do
    {
        lmove = (lmove + 1) % RANKS;
    }
    while (!comphand[lmove] || (comphand[lmove] == CARDS) );
	asked[lmove] = 1;

	printf("I ask you for: %s.\n", cards[lmove]);
	return(lmove);
}

static int
drawcard(int player, int *hand)
{
int card;

	while (deck[card = nrandom(RANKS)] == 0)
		; /* nothing */
	++hand[card];
	--deck[card];
	if(player == USER || hand[card] == CARDS)
    {
		printplayer(player);
		printf("drew %s", cards[card]);
		if(hand[card] == CARDS)
        {
			printf(" and made a book of %s's!\n", cards[card]);
			chkwinner(player, hand);
		}
        else
        {
			printf(".\n");
        }
	}
	return(card);
}

static int
gofish(int askedfor, int player, int *hand)
{
	printplayer(OTHER(player));
	printf("say \"GO FISH!\"\n");
	if(askedfor == drawcard(player, hand))
    {
		printplayer(player);
		printf("drew the guess!\n");
		printplayer(player);
		printf("get to ask again!\n");
		return(1);
	}
	return(0);
}

static void
goodmove(int player, int move, int *hand, int *opphand)
{
	printplayer(OTHER(player));
	printf("have %d %s%s.\n",
	    opphand[move], cards[move], opphand[move] == 1 ? "": "'s");

	hand[move] += opphand[move];
	opphand[move] = 0;

	if(hand[move] == CARDS)
    {
		printplayer(player);
		printf("made a book of %s's!\n", cards[move]);
		chkwinner(player, hand);
	}

	chkwinner(OTHER(player), opphand);

	printplayer(player);
	printf("get another guess!\n");
}

static void
chkwinner(int player, int *hand)
{
int cb, i, ub;

	for(i = 0; i < RANKS; ++i)
    {
		if(hand[i] > 0 && hand[i] < CARDS)
        {
			return;
        }
    }
	printplayer(player);
	printf("don't have any more cards!\n");
	printf("My books:");
	cb = countbooks(comphand);
	printf("Your books:");
	ub = countbooks(userhand);
	printf("\nI have %d, you have %d.\n", cb, ub);
	if(ub > cb)
    {
		printf("\nYou win!!!\n");
		if(nrandom(1024) == 0723)
        {
			printf("Cheater, cheater, pumpkin eater!\n");
        }
	}
    else if(cb > ub)
    {
		printf("\nI win!!!\n");
		if(nrandom(1024) == 0723)
        {
			printf("Hah!  Stupid peasant!\n");
        }
	}
    else
    {
		printf("\nTie!\n");
    }
	exit(0);
}

static void
printplayer(int player)
{
	switch (player)
    {
	case COMPUTER:
		printf("I ");
		break;
	case USER:
		printf("You ");
		break;
	}
}

static void
printhand(int *hand)
{
int book, i, j;

	for(book = i = 0; i < RANKS; i++)
    {
		if(hand[i] < CARDS)
        {
			for(j = hand[i]; --j >= 0;)
            {
				PRC(i);
            }
        }
		else
        {
			++book;
        }
    }

	if(book)
    {
		printf(" + Book%s of", book > 1 ? "s" : "");
		for(i = 0; i < RANKS; i++)
        {
			if(hand[i] == CARDS)
            {
				PRC(i);
            }
        }
	}
	putchar('\n');
}

static int
countcards(int *hand)
{
int i, count;

	for(count = i = 0; i < RANKS; i++)
    {
		count += *hand++;
    }
	return(count);
}

static int
countbooks(int *hand)
{
int i, count;

	for(count = i = 0; i < RANKS; i++)
    {
		if(hand[i] == CARDS)
        {
			++count;
			PRC(i);
		}
    }

	if(!count)
    {
		printf(" none");
    }

	putchar('\n');
	return(count);
}

static void
init(void)
{
int i, rank;

	for(i = 0; i < RANKS; ++i)
    {
		deck[i] = CARDS;
    }

	for(i = 0; i < HANDSIZE; ++i)
    {
		while (!deck[rank = nrandom(RANKS)])
        {
			;
        }

		++userhand[rank];
		--deck[rank];
	}

	for(i = 0; i < HANDSIZE; ++i)
    {
		while (!deck[rank = nrandom(RANKS)])
        {
			;
        }

		++comphand[rank];
		--deck[rank];
	}
}

static int
nrandom(int n)
{
	return((int)rand() % n);
}
