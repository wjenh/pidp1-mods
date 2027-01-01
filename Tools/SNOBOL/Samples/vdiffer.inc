* vdiffer.inc - VDIFFER(A,B), as SPITBOL has it.
*
* It gives A when A and B differ, and fails when they are the same.
* VDIFFER(X) gives X when it is not the null string, and (VDIFFER(X), 'none') always gives something.
        DEFINE('VDIFFER(A,B)')                  :(VDIFFER.END)
VDIFFER VDIFFER = DIFFER(A,B) A                 :S(RETURN)F(FRETURN)
VDIFFER.END
