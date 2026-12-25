## Using the pidp-1 configuration file

This document describes /opt/pidp1-mods/pidp1.config and how to use it.

This is version 1.10; it will be updated as needed.\
Edit date 23-Dec-2026\
Add the Philco READ display settings

## What is the configuration file?

It is a text file that allows runtime configuration of many aspects of the pidp-1 emulator as well
as various IOTs.

The config file has a simple format.\
Lines starting with '#' are comments and are ignored.\
Empty lines are ignored.\
Embedded spaces are ignored.\
Otherwise, a line of the form 'xxx=yyy' is expected.\
The meaning of 'yyy' depends upon the option.\
For an option that is on or off, 'y', 'yes', or 'on' means enable, anything else means disable.\
For a numeric option, it can be an integer or a floating-point number *nn.nn*.\
Anything else is a string option, the string following the *=* is its value.

Most options are built-in but new ones can be added for use in IOTs.\
If an option that is not built in is seen, it is added to a list of extra options that
can be accessed via functions in the .../src/blincolnlights/pdp1/configuration.c library.
An example can be found in the source code for the IOT_45 line printers.

- If it is a boolean setting, the onOff field in the extra option is set.
- If it is a string of digits 0-9 and minus signs, the ivalue field is set and the fvalue field will be NAN.
- If it also has a '.', the fvalue field is set and the ivalue field is set to the integer part.
- Otherwise, the setting is kept as a string and the strvalueP field set to it.

For any value type not seen, onOff is false, strvalueP is null, fvalue is NAN, ivalue is zero.
Use isnan() from math.h to test fvalue.

## Settings

These are the settings read by pidp-1, by the provided IOTs and by the programs that come with
them.
The sample configuration file, /opt/pidp1-mods/pidp1.config.example, explains each one and gives
its default.
Read it before changing a setting.

"Reader" is the program that reads the setting:
- pdp1: the emulator itself
- IOT_n: the IOT plugin for that device
- newpanel: the hardware panel driver
- p7sim: the standalone Type 30 display
- pdp1_periph: the unified control gui

### When a change takes effect

Every setting is read when the emulator starts and most are read again when the file is
reloaded.
Pdp1control reload sends the emulator a SIGHUP, and pdp1central's Save or Reload does the same.
The emulator then re-reads its settings and each loaded
IOT that has an update function re-reads its own settings.
The exceptions:
- sdb, dpyshift, twoscreens and lightpen, and aperture for the Type 30, are read by their IOTs
  each time the pdp-1 goes into run state, START or CONTINUE; a change applies at the first run
  after the reload.
- ad1port, ad1remoteport, fasttyo, lptType64, lptLineSpacing, lptLines and lptNoFF are read
  once, so a change needs the emulator restarted, as does displaytiming for the Type 30's
  timing.
  The Type 340's follows a reload.
- The panel settings are read by the hardware panel driver which pdp1control reloadpanel
  reloads; panelrealtime applies only when the driver starts.
- guilightpen applies when pdp1_periph starts.
-  aperture, two340charsets, pidp1timing and the panel settings keep their old
  value when their line is removed, so going back to the default needs a restart.

### The debugger server

| Setting | Reader | What it does |
|---|---|---|
| ad1port | pdp1 | The loopback port ad1 and fastload connect to; 0 or off disables it |
| ad1remoteport | pdp1 | A port on all interfaces as well, off by default; it has no authentication |

### The throttle

| Setting | Reader | What it does |
|---|---|---|
| throttleburst | pdp1 | How far, in microseconds, simulated time must lead the wall clock before the throttle waits; 0 to 250, default 10 |
| throttlequantum | pdp1 | The longest single wait, in microseconds |
| throttlespin | pdp1 | The end of each wait, in microseconds, spent spinning instead of sleeping |
| throttlemaxlag | pdp1 | How far, in milliseconds, the emulator may fall behind before the rest is forgiven |

### The CPU

| Setting | Reader | What it does |
|---|---|---|
| lailia | pdp1 | The PDP-1D lai and lia instructions, and lsw/swp |
| core1D | pdp1 | The core PDP-1D extensions |
| crosspoint | pdp1 | The PDP-1D memory crosspoint switch mode |
| all1D | pdp1 | All the PDP-1D extensions, including restrict mode (erm, lrm) and crosspoint |
| muldiv | pdp1 | Hardware multiply and divide |
| sbs16 | pdp1 | The 16-channel sequence break system |
| newmemfile | pdp1 | Save memory images in the newer, readable format |

### Displays and the lightpen

| Setting | Reader | What it does |
|---|---|---|
| sdb | IOT_7 | The Type 33 symbol generator's extended dpy |
| dpyshift | IOT_7 | The origin-shifting extended dpy; can conflict with sdb |
| twoscreens | IOT_7 | Dual Type 30 screens, untested |
| lightpen | IOT_7, IOT_27 | Lightpen support on the Type 30 and the Type 33 |
| aperture | pdp1, IOT_7 | The lightpen's aperture, for the Type 340 and the Type 30 |
| two340charsets | Type 340 IOT | Lower-shift characters from a second character set |
| guilightpen | pdp1_periph | The lightpen in the unified control gui |
| type30lightpen | p7sim | The lightpen in the standalone Type 30 display |
| type30size | p7sim | The standalone Type 30 display's size |
| type30border | p7sim | The standalone Type 30 display's border |

### Audio

Read Docs/UsingAudio.md before changing these.

| Setting | Reader | What it does |
|---|---|---|
| audio | pdp1 | Allows audio; the sound starts when pdp1audio on, the audio-on desktop icon or pdp1central's Audio button turns it on. pdp1central shows it as "audio enabled" |
| cutoff | pdp1 | The low-pass cutoff of all four program flag channels, in Hz |
| cutoff1, cutoff2, cutoff3, cutoff4 | pdp1 | The cutoff of one channel, overriding cutoff |
| gain | pdp1 | The mixer gain |
| tuning | pdp1 | Shifts the frequency; SDL3 only |
| samplerate | pdp1 | Samples a second sent to SDL |
| audiodepth | pdp1 | Milliseconds of sound kept queued ahead of the device |

### Devices

| Setting | Reader | What it does |
|---|---|---|
| fasttyo | IOT_3 | Typewriter output at 200 characters a second instead of 10 |
| lptType64 | Printer IOT | A Type 64 line printer instead of a Type 62 |
| lptLineSpacing | IOT_45 | Lines advanced for each spacing setting |
| lptLines | Printer IOT | Lines per page |
| lptNoFF | Printer IOT | Newlines instead of a form feed character |
| microtapesbs | Microtape IOT | The Type 550 microtape's sequence break channel; 2 by default |
| drumfile | Drum IOT | The file to load into pdp23drum as the working image, none by default |

### The plotter

Read Docs/UsingThePlotter.md before changing these. Each is read when the IOT loads and again
at a reload.

| Setting | Reader | What it does |
|---|---|---|
| plottermodel | IOT_73 | The CalComp model, 560, 563 or 565: its step time and paper width; 560 by default |
| plotterstep | IOT_73 | The step time in microseconds, overriding the model's |
| plotterpendown, plotterpenup | IOT_73 | The pen's down and up times in milliseconds; 100 by default |
| plotterfile | IOT_73 | The PNG the paper is written to; a %d in it numbers the sheets. plotter.png by default |
| plotteridle | IOT_73 | Seconds idle after drawing before the sheet is written; 5 by default, 0 for never |
| plotterpen | IOT_73 | The pen's width in steps, 1 to 50 |
| plottersbs | IOT_73 | The sequence break channel, 1 to 15; off by default |
| plottercks | IOT_73 | The cks bit of the plotter's free flag; 7 by default |
| plotterorigin | IOT_73 | Where the pen starts, in steps from the left edge |

### The IBM 1301 disk

Read Docs/UsingIBM1301Disk.md before changing these.
Each is read when the IOT loads and again at a reload.
The first two take effect once no disk command is busy.

| Setting | Reader | What it does |
|---|---|---|
| ibm1301modules | IOT_10 | Modules installed, 1 to 10; 2 by default |
| ibm1301file | IOT_10 | Each module's image file, a %d in it for the module number, /opt/pidp1-mods/ibm1301m%d by default |
| ibm1301format | IOT_10 | The modules' format key-lock switches at WRITE allowing DWRF, off by default |
| ibm1301sbs | IOT_10 | The sequence break channel, 0 to 15, 2 by default |
| ibm1301cks | IOT_10 | The cks bit of end, unusual end, or attention, 0 to 17, 10 by default |

### The Philco READ displays

Read Docs/UsingPhilcoREAD.md before changing these.
Each is read when the IOT loads and again at a reload.
A change takes effect the next time run state is entered.

| Setting | Reader | What it does |
|---|---|---|
| philcoread | IOT_10 | Turns on the Philco READ display consoles, on by default |
| philcoport | IOT_10 | The TCP port the display clients connect to, 3420 by default |

### The hardware panel

| Setting | Reader | What it does |
|---|---|---|
| panelbrightness | newpanel | The brightness cap, 0 to 100 |
| panelonalpha, paneloffalpha | newpanel | The lamps' turn-on and turn-off rates |
| panelrealtime | newpanel | Realtime priority for the panel driver |
| panellevels | newpanel | Brightness levels, 8 to 64 |
| panelcycletime | newpanel | How often the lamp brightnesses are recomputed, in microseconds |
| panelscantime | newpanel | The time to scan one row of lamps, in microseconds |

### Timing statistics

| Setting | Reader | What it does |
|---|---|---|
| pidp1timing | pdp1 | Append the emulator's timing to /tmp/pidp1-timing.txt at each stop |
| displaytiming | pdp1, Type 340 IOT | Append the display threads' timing to /tmp/pidp1-340timing.txt and /tmp/pidp1-dpytiming.txt |

### No longer used

| Setting | What happens |
|---|---|
| shared | Ignored, with a message. ad1 and fastload reach the emulator over TCP |
| alpha, alpha1, alpha2, alpha3, alpha4 | Ignored, with a message. The audio filters are set by cutoff, in Hz |
