* compare.inc - compares strings, as SPITBOL does.
*
* LEQ(A,B)     succeeds when A and B are the same characters, as 5 and '5' are.
* LNE(A,B)     succeeds when they are not.
* LLT(A,B)     succeeds when A comes before B.
* LLE(A,B)     succeeds when A does not come after B.
* LGE(A,B)     succeeds when A does not come before B.
*
* Each gives the null string, or fails.
* LGT is built in.
        DEFINE('LEQ(A,B)')
        DEFINE('LNE(A,B)')
        DEFINE('LLT(A,B)')
        DEFINE('LLE(A,B)')
        DEFINE('LGE(A,B)')                      :(COMPARE.END)
LEQ     (LGT(A,B), LGT(B,A))                    :S(FRETURN)F(RETURN)
LNE     (LGT(A,B), LGT(B,A))                    :S(RETURN)F(FRETURN)
LLT     LGT(B,A)                                :S(RETURN)F(FRETURN)
LLE     LGT(A,B)                                :S(FRETURN)F(RETURN)
LGE     LGT(B,A)                                :S(FRETURN)F(RETURN)
COMPARE.END
