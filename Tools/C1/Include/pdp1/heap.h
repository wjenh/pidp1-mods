/* pdp1/heap.h - what the heap holds free:

       heap_free()  Returns the words of the heap's free blocks, each
                    block's header word counted with it.
                    A fresh default heap gives 1024.
                    The largest request that can succeed is at most
                    2 x (the largest free block - 1) chars, so a total is
                    no promise that one request of that size fits.

   The heap is set aside only when the program reaches malloc, calloc,
   realloc, free or heap_free.
   #pragma heap sizes and places it, and c1 -map lists its runs.
   A program has at most 65536 words, so the total is always an unsigned.
   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_HEAP_H
#define _C1_PDP1_HEAP_H

unsigned heap_free(void);

#endif
