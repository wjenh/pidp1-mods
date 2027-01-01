* sort.inc - SORT(A,C) and RSORT(A,C), as SPITBOL has them.
*
* SORT gives a new array with the rows of A in order, and RSORT one with them in the opposite order.
* A is a table, an array of one dimension or an array of two.
* It does not change.
* C is the column to sort by, the first when it is left out.
* A table has its keys in column 1 and its values in column 2.
* For an array of data of the program's, C is the name of the field to sort by.
*
* Numbers are in order by their values and strings by their characters, with all strings before all
* numbers.
* Rows that are the same in C stay in the order they had.
* Both fail when A is an empty table or has more dimensions, and when it has no column C.
*
* It is a merge sort.
* 50 rows take about 1,200 statements, and 100 about 2,500.
* Its labels are SORT, RSORT and those that start with SORT and a period.
        DEFINE('SORT(A,C)')
        DEFINE('RSORT(A,C)')
        DEFINE('SORT.(A,C,DOWN)B,BASE,E,FIRST,I,K,L,LAST,M,N,O,P,Q,R,S,STRINGS,W')
        DEFINE('SORT.MIXED(X,Y)')               :(SORT.END)
SORT    SORT = SORT.(A,C,0)                     :S(RETURN)F(FRETURN)
RSORT   RSORT = SORT.(A,C,1)                    :S(RETURN)F(FRETURN)

* Finds the rows, BASE + 1 to BASE + N, and the columns, FIRST to LAST.
* W is null when there are none.
SORT.   (IDENT(DATATYPE(A),'ARRAY'), A = CONVERT(A,'ARRAY')) :F(FRETURN)
        PROTOTYPE(A) (BREAK(',') . N ',' REM . W | REM . N '' . W)
        W ','                                   :S(FRETURN)
        N (BREAK(':') . BASE ':' | '' . BASE) REM . N
        BASE = (DIFFER(BASE) BASE, 1) - 1
        N = N - BASE
        W (BREAK(':') . FIRST ':' | '' . FIRST) REM . LAST
        FIRST = IDENT(FIRST) 1
        C = IDENT(C) FIRST
* K has what is sorted by, and P the numbers of the rows in the order found so far.
        K = ARRAY(N)
        P = ARRAY(N)
        Q = ARRAY(N)
        DIFFER(W)                               :F(SORT.1)
        (GE(C,FIRST) LE(C,LAST))                :F(FRETURN)S(SORT.2)
SORT.1  INTEGER(C)                              :F(SORT.2)
        EQ(C,1)                                 :F(FRETURN)
SORT.2  P<I = I + 1> = I                        :F(SORT.3)
        K<I> = (DIFFER(W) A<BASE + I,C>, INTEGER(C) A<BASE + I>, APPLY(C,A<BASE + I>))
        STRINGS = IDENT(DATATYPE(K<I>),'STRING') STRINGS + 1 :(SORT.2)
* SORT.AFTER is the function that compares.
SORT.3  OPSYN('SORT.AFTER',(EQ(STRINGS,N) 'LGT', EQ(STRINGS,0) 'GT', 'SORT.MIXED'))
        S = 1

* Merges each two runs of S rows in P to one in Q.
* L and R are the last rows taken from each, M and E their ends, and O the last row put in Q.
SORT.4  O = LT(S,N) 0                           :F(SORT.8)
SORT.5  L = LT(O,N) O                           :F(SORT.7)
        R = M = (LT(O + S,N) O + S, N)
        E = (LT(M + S,N) M + S, N)
SORT.6  LT(R,E) (EQ(L,M), EQ(DOWN,0) SORT.AFTER(K<P<L + 1>>,K<P<R + 1>>),
+         EQ(DOWN,1) SORT.AFTER(K<P<R + 1>>,K<P<L + 1>>)) :F(SORT.6A)
        Q<O = O + 1> = P<R = R + 1>             :(SORT.6)
SORT.6A Q<O = LT(L,M) O + 1> = P<L = L + 1>     :S(SORT.6)F(SORT.5)
SORT.7  B = P
        P = Q
        Q = B
        S = S * 2                               :(SORT.4)

* Copies the rows in their new order, a column at a time.
* A subscript past the last row ends each.
SORT.8  SORT. = ARRAY(PROTOTYPE(A))
        I = 0
        DIFFER(W)                               :S(SORT.10)
SORT.9  SORT.<BASE + (I = I + 1)> = A<BASE + P<I>> :S(SORT.9)F(RETURN)
SORT.10 SORT.<BASE + (I = I + 1),FIRST> = A<BASE + P<I>,FIRST> :S(SORT.10)
        I = 0
        FIRST = LT(FIRST,LAST) FIRST + 1        :S(SORT.10)F(RETURN)

* Succeeds when X comes after Y.
* One is a string and the other may not be.
SORT.MIXED (IDENT(DATATYPE(X),'STRING') IDENT(DATATYPE(Y),'STRING') LGT(X,Y),
+         DIFFER(DATATYPE(X),'STRING') (IDENT(DATATYPE(Y),'STRING'), GT(X,Y))) :S(RETURN)F(FRETURN)
SORT.END
