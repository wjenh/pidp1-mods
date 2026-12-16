/* wormpragmas.c - c1's pragmas for worm.c, whose source is not changed.
   It is named first on c1's command line, so c1 compiles it first.
   worm's two windows take about 1,080 words of the heap, about 1,010 of
   them for the screen's entire field.
   That is past the default heap of 1,024 words, and each link of the worm
   takes a few more, so the heap takes every free word. */

#pragma heap(all)
