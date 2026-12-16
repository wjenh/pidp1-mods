// interp.h - c1's host interpreter of the intermediate form.
// -interp runs the program's IR, as generated and as am1 placed it, with the
// run-time's byte, stack, block, console output, fault and exit routines
// modeled, and stops a program "not modeled" at anything else it runs.

#ifndef INTERP_H
#define INTERP_H

// The step limit when -interp-steps gives none.
// It is about 100 seconds of the machine at 5 microseconds an instruction.
#define INTERP_DEFAULT_STEPS 20000000L

// The exit statuses of a run.
// ENDED: the program ended by main returning, by exit or by a fault.
// STOPPED: the run stopped at code not modeled, at the step limit or on an
// internal error.
#define INTERP_ENDED 0
#define INTERP_STOPPED 2

// Control: add and sub without the end-around carry, which a test of ones'
// complement must catch.
extern int gInterpNoCarry;
// -interp-steps: the instructions a run may take.
extern long gInterpSteps;

int interpRun(const char *lstPathP, const char *symPathP, const char *am1PathP, const char *runtimeDirP);

#endif
