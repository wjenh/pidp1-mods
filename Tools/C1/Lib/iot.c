// iot.c - one IOT whose device field and pulses the library chooses at
// run time, for the drivers written in C.
// These are the line printer and the host's files in fd.c, and the
// plotter in plotter.c.
// c1 has no instruction with a variable field, so the IOT is built in a
// word and run by xct.
// Being C with __asm, it is placed in any bank, as the drivers that call
// it are.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

// Runs the IOT 0720000 + bits, bits being its wait bit (010000), pulses
// and device, with io in IO.
// Returns IO as the IOT leaves it.
int
__c1_iot(int bits, int io)
{
    __asm("lac %bits\n"
          "ior [0720000]\n"
          "dac %bits\n"
          "lio %io\n"
          "xct %bits\n"
          "dio %io");
    return io;
}

// Runs the IOT as __c1_iot does and stores AC, as the IOT leaves it, at acP.
// AC is unsigned because IOT 40's seek leaves its position's low 18 bits there.
// Returns IO as the IOT leaves it.
int
__c1_iotac(int bits, int io, unsigned *acP)
{
unsigned ac;

    __asm("lac %bits\n"
          "ior [0720000]\n"
          "dac %bits\n"
          "lio %io\n"
          "xct %bits\n"
          "dio %io\n"
          "dac %ac");
    *acP = ac;
    return io;
}
