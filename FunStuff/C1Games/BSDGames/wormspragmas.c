/* wormspragmas.c - c1's pragmas for worms.c, whose source is not changed.
   It is named first on c1's command line, so c1 compiles it first.
   worms keeps the worms and its map of the screen, a word for each of the
   screen's 1,920 places, in the heap.
   The heap needs 3,000 words. */

#pragma heap(3000)
