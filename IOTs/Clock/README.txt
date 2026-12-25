This is an implementation of the BBN timesharing clock, only available on the PDP-1D.
It provides a millisecond clock that can be read, as well as providing a 32 msec and 1 minute sbs interrupt.
If sbs16 is enabled, a different channel can be assigned to each.

Three nonstandard features are added, a millisecond countdown timer, a special 'clock' that reads the
emulator's time, simtime, and extended control of sbs/sbs16 mode;

These are not authentic, but convenient.
For the sbs extended control, this is necessary.
The sbs system was not field configurable, but here programs written for both versions can be run.
This lets those programs set the mode they need without having to edit the configuration file each time.

See the UsingTimesharingClock.md in the Docs directory for details.
