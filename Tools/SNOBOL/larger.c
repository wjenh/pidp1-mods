// larger.c - the devices of the larger build, which is given to c1 in place of standard.c.
#ifdef __c1__
#pragma device(tty, ptr, ptp, ufs, dcs, lpt, drum, microtape, fs)
#endif
