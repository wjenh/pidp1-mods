These are SNOBOL4 programs and files that a program can include.
Each file has instructions at the beginning of it.
To run one on the PDP-1, copy it and any file that it includes to the emulator's working directory.

Programs:
hello.sno asks for names and greets each one.
words.sno counts the words after its END line.
number.sno copies a file and numbers its lines.
calc.sno works out expressions that you type.
names.sno sorts names by their last word.
tree.sno lists the words after its END line in order.
mean.sno prints the mean and the standard deviation of some numbers.
trace.sno traces a function that calls itself.
doctor.sno talks with you about yourself.
numerals.sno converts decimal numbers to Roman numerals and vice-versa

Files to include:
compare.inc has LEQ, LNE, LLT, LLE and LGE, which compare strings.
sort.inc has SORT and RSORT, which sort an array or a table.
sqrt.inc has SQRT, the square root.
vdiffer.inc has VDIFFER, which returns its argument when it differs from another.
