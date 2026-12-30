The orbits of the five outer planets, in ALGOL 60.
This is J. A. Zonneveld's program JAZ164 of the Mathematical Centre, Amsterdam, with its data.
It expects a60 to have already been installed.
To compile it, just type:

a60 -O jaz164.a60

jaz164.a60     the program
mc.a60         the Mathematical Centre's procedures that it uses

It prints its data, and then the positions of Jupiter, Saturn, Uranus, Neptune and Pluto on
three dates, 500 days apart. The first is 6 January 1941. The dates are Julian dates.
The positions are x, y and z in astronomical units, measured from the sun.

It prints on the console, which is the typewriter with sense switch 6 on
and a telnet connection to port 2030 with it off.
It takes about two and a half minutes on the PDP-1.

It can also be compiled with -linux to run on Linux:

a60 -linux -O jaz164.a60
./jaz164

The last number of the data is the tolerance. A smaller one gives shorter steps, and takes longer.
It is 1e-4, the first of the three that the thesis has. The others are 1e-6 and 1e-8.
A real has about 7 digits on the PDP-1, so its results differ from the thesis's after the sixth decimal.
On Linux they are the same as the thesis's, except for a last digit here and there.
jaz164.a60 says where the program and its data are from.
