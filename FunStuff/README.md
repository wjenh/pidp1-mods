## PDP-1 example programs

These directories contain various programs written in am1 assembler
or the c1 C cross-compiler.\
Each directory has a makefile, just type make in one.

## What programs are there?

- [SignalAnalysis](SignalAnalysis/README.md) displays a waveform and 256-point FFT power spectrum 
  on the Type 340, using drum or named Microtape recordings.
- Pong contains the pong game converted from the original macro to am1
- Rotator contains a program that will cycle through up to 6 programs, one per minute, from the drum
- Switcher contains a program that will listen for a telnet connection and ask for a program to run
- Demos contains a collection of various demonsrations of some of the added IOTs
- Adventure is the classic Woods PDP-10 Adventure game, completely implemented
- Dacmusic contains a full 4 channel music sythesizer extension of Sampson's classic music system
- Eliza is the original Eliza psychiatrist program
- Focal is the FOCAL programming language
- Life is the Game of Life, running on the Type 340 display
- Pong is a reimplementation of the game in am1 assembler
- Rain is a pair of little demos of simultaneous music and graphics, Type 30 and Type 340 displays
- Shrdlu is the full Winograd SHRDLU from the PDP-6, derived from the original sources
- Sketchpad is the full Sutherland Sketchpad from the TX-2, implemented from the orginal thesis
- ZMachine is a full v3 compatible ZMachine that will run Beyond Zork

## What's in Demos?

- symgen, cg200chars, cgdemo, and cfgast demonstrate the Type 33 Symbol Generator
- lightpen, demonstrates the light pen, use with the p7sim or Ian S's display only
- drawLines, a semi-recreation of the original lightpen line drawing program
- programSelector, allows picking and running a program from the drum using the light pen
- findAndTrack, another light pen demo that lets you move a cross around the screen
- dual, concurrent display of text using both the Type 30/33 and Type 340/342 display systems

## What's in Type340Demos?

This is a collection of demos for the Type 340 display and the lightpen
- cube, cube2, cube3 are different rotating cube programs, cube2 is quite complex
- bouce, a bouncing ball
- lander, Lunar Lander redone for the Type 340
- miscellaneous other demos of the Type 340's capabilities

## What's in C1Demos?

This contains a number of C programs, either classic classic games from Unix or reimplementations of
the Type 30 and Type 340 am1 demo programs.

It includes:
- Rogue, the 4.3BSD Tahoe version for either a VT-100 telnet or the Type 340 display
- SuperStarTrek, the full BSD version
- Fortune, the original Unix version
- Hangman, the original Unix version
- an assortment of other games such as backgammon, Go Fish, Hunt the Wumpus, and more
