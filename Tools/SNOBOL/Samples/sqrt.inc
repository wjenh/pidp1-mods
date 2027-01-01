* sqrt.inc - SQRT(X), as SPITBOL has it.
*
* It gives the square root of a number, a real.
* It fails when X is below 0.
        DEFINE('SQRT(X)')                       :(SQRT.END)
SQRT    SQRT = GE(X,0) (X + 0.0) ** 0.5         :S(RETURN)F(FRETURN)
SQRT.END
