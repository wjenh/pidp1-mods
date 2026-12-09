## Using pdp1central

This document describes pdp1central, the desktop control window for the pidp-1 emulator.

This is version 1.23\
Edit date 09-Dec-2026\
Add Disks, the IBM 1301 settings, and delete entry for a libraries

## What is pdp1central?

pdp1central is one window that does what the scripts in /opt/pidp1-mods/bin do from a desktop:
- it shows which of the emulator's programs are running;
- it starts, stops, restarts, and reloads the emulator;
- it runs, continues, and halts the pdp-1, just as the panel's Start, Continue, and Stop do;
- it selects the start-time choices: the interface, the t30dpy display, the Soroban typewriter, the
  front panel and the USB paper tape;
- it mounts paper tapes in the reader and saves what the punch punches;
- it fast-loads a tape into the running pdp-1's memory using fastload or with ovlload
  for a program with drum overlays;
- it mounts and unmounts microtapes on the Type 550 drives using mtp, choosing from a tape library;
- it copies drum images from a library onto the Type 23 drum, and saves the drum to the library;
- it copies IBM 1301 disk images from a library onto the disk's modules, and saves a module to
  the library;
- it turns the emulator's sound on and off;
- it opens the Soroban typewriter, t30dpy, and console windows;
- it sets the running emulator's gain, audio filters, tuning, sample rate, and its multiply and
  divide option, on the Live tab;
- it edits /opt/pidp1-mods/pidp1.config, the configuration file, setting by setting;
- it has selectable color schemes with single colors changeable in a configuration file.

It runs on the same machine that runs the emulator.
Pdp1central starts, stops, and reloads the emulator and starts t30dpy and Soroban by running bin/pdp1control.sh
so the two always do the same thing.

## Starting it

Use the pdp1central desktop icon or type

```
pdp1central
```

Using Exit or closing the window leaves pdp1central and does not stop the emulator or anything else it started.
If a start, stop, or file dialog is still running, pdp1central waits for it to finish first.
Exit again to leave immediately.

Options:
- -r *root*: the install directory, /opt/pidp1-mods by default.
- -s *schema*: the settings description, *root*/src/pdp1central/pidp1config.schema by default.

## The window

### Moving and resizing

The window can be moved by its title bar and resized using the standard edge and corner grabs.
An additional drag mode is available to work around deficiences in the Pi Trixie window manager.
Holding the right mouse button down in the window allows moving it, the same functionality that t30dpy provides.

On a display too short for the full window, it opens only as tall as the display allows.
A tab too tall for the window then gets a scroll bar at its right edge.
The lights, buttons and tabs stay in view above it while the rest of the tab scrolls.
The tab contents scroll except when over a list with a scroll bar of its own, then the list scrolls.

### The top strip

A light for each program the chosen start-time choices run, green when it is running:
- pdp1, the emulator;
- the panel driver: panel_pidp1 for the PiDP-1 hardware, vpanel_pdp1 for the on-screen panel;
- the front end: pdp1_periphES for gui, pdpsrv for web, t30dpy for apps;
- t30dpy, when *Also launch: t30dpy* is checked with gui or web;
- the USB tape monitor, when USB paper tape is chosen;
- port 1040, the emulator's command port, green when it accepts a connection.

Then the buttons:
- Launch, Terminate and Restart run pdp1control start, stop and restart to control the emulator.
  They start and stop the emulator, not the programs.
- Start, Continue and Stop operate the pidp-1 through the emulator's command port.
  - Start is the PDP-1 control panel Start switch and begins execution at the address set in the address switches
  - Continue is the Continue switch
  - Stop is the Stop switch
- Reload runs pdp1control reload, the emulator rereads pidp1.config.
- Exit leaves pdp1central.

Start and Continue can be clicked only while the emulator is halted, and Stop only while it runs.
Pdp1central asks the emulator once a second whether it is running, so a halt by the program, by
the panel, or by ad1 shows within a second.
With the power switch off, all three are disabled.
Each key does what the PDP-1 control panel does.

While running, the buttons are disabled and the strip shows what operation is running and for how long.
An error is shown under the strip until the next click or key press; an error the click or key
itself causes stays until the next click or press.

Teminate ends the emulator first, then the t30dpy display, which normally closes by itself when the
emulator stops.
Either still open after 3 seconds is ended.
A Soroban window closes by itself when the emulator stops.

### The Control tab

**Start-time choices.**

Interface (gui, web or apps), Also launch (t30dpy, Soroban),
Front panel (PiDP-1 hardware or virtual) and USB paper tape (yes or no).
A click saves the choice at once, and it is used at the next start or restart.
The line next to the Also launch boxes shows who has the display and who has the typewriter.

*t30dpy* starts the t30dpy display along with the gui or web front end.
Apps always starts t30dpy, the box is shown checked and cannot be changed.
The emulator sends the display to one window at a time, the last one to connect:
- with gui, t30dpy starts once pdp1_periphES has connected; t30dpy has the display and the
  gui's display window stays blank;
- with web, t30dpy has the display until the browser's display panel is opened; the browser
  then has it and t30dpy closes.

t30dpy starts only once the emulator is ready for it, at most 5 seconds after the emulator
starts, it closes if it cannot connect.

*Soroban* opens the typewriter terminal at start, as the Soroban desktop icon does,
lxterminal -e "telnet localhost 1041".
The emulator gives the typewriter to one window at a time, the first one to connect, and
refuses the others:
- with apps there is no other typewriter, Soroban is the one;
- with web, Soroban keeps the typewriter, and the browser's typewriter panel gets nothing while
  the Soroban window is open;
- with gui, pdp1_periphES needs the typewriter to start at all, so Soroban is not started; the
  box is grayed and keeps its value for when web or apps is chosen again.

Soroban starts once the emulator is ready for it, at most 5 seconds after the emulator starts,
and is not started on a system without a desktop.

**Fast load.**

Load... opens a file dialog, and loads the chosen rim or bin paper tape, either macro or am1,
straight into the running pdp-1's memory with fastload, then starts it without the time a
paper tape read takes.
A running program is stopped first.
A tape whose am1 source has a stop directive is loaded and not started.
The line next to the button says what the last load did or why Load... cannot be used:
the emulator is not running or ad1port is off in pidp1.config.
Only one client can be connected.
With ad1 attached the load fails and the reason is shown.

**NOTE** that the file chooser is yad's GTK3 version when yad is installed.
Without yad, zenity's chooser is used, and it has a bug that is not pdp1central's:
if you select a parent directory from the top of the chooser, it forgets the filter and shows
all files until you change the filter to all and back to the filtered set.

The pdp1-mods install.sh script will install yad.
If you want to install it yourself:
```
sudo apt install yad
```

Both the yad and zenity versions sometimes close before they add a selection to the recent list,
pdp1central now adds every file you choose to the recent list itself.
A file saved under a new name shows under Recent once it has been written.

A program with drum overlays (UsingOverlays.md) is loaded with ovlload which then writes the overlays
to the drum and loads the root tape.
This happens when the tape chosen also has a .ovl with it in the same directory or when
prog.ovl itself is chosen.
The tape and the .ovl must have been assembled together.
If their modification times are more than 5 seconds apart, nothing is loaded and an error given.
Assemble again or remove an .ovl file left from an older build of a program that no longer has
overlays.
The line next to the button then says "with overlays" and reports if ovlload wrote over another tool's
data on the drum.
The Log tab list the tracks.
A drum image picked on the Drums tab afterwards replaces the whole drum, overlays included,
so pick the drum first, then load.

**Paper tape reader.**
- Mount... opens a file dialog, and mounts the chosen tape.
- Remount last mounts the last tape again, causing a read from the start.
- Unmount takes the tape out of the mount file.

The emulator cannot be asked what is mounted, pdp1central shows only what it mounted itself.
Pdp1central remembers the tape only while it runs.

**Paper tape punch.**

Save punch to... opens a file dialog, punch punches to the chosen file.

Tape commands go to the running front end as the regular tape scripts send them.
When no front end is running, they go straight to the emulator.
Under the apps interface that is the usual case, apps does not start tapevis,
the window that shows the reader and punch tapes.
To watch the tapes, run /opt/pidp1-mods/bin/tapevis yourself, tape commands then go to it.
The web interface's front end does not save the punch to a file.
A path with a space in it cannot be sent, since the command ports split at spaces.

**IMPORTANT!** Don't use Save until the program has finished producing a tape.
The punch output goes to a temporary file.
If it isn't complete or doesn't exist, punch will either save only part of the output
or save nothing.

**Audio.**

The button turns the emulator's sound on or off, as pdp1audio on and off do.
The audio enabled setting only allows audio; this is what starts it.

The indicator shows what the last click set: "is on", "is off", or "not set here yet" before the
first click and after pdp1central starts, stops, or restarts the emulator.
A change made elsewhere, with pdp1audio or the desktop audio icons, is not shown.
When the emulator is not running the indicator reads "pidp1 not running".

A reload sets the sound back to what the audio enabled setting says.
When pdp1central reloads the emulator after a click, it puts the sound back as the click set it.
A reload made elsewhere, by pdp1control reload, is not undone.

**Companions.**

The three buttons open the windows that go with the emulator using the same commands as the
desktop icons:
- Soroban opens a terminal on the typewriter,
  lxterminal -e "telnet localhost 1041".
- t30dpy opens the t30dpy display, /opt/pidp1-mods/bin/t30dpy.
- Pdp1 monitor opens the emulator's screen console, not generally useful except to see
  error messages.
  Ctrl-A d exits it as does closing the window, the emulator continues to run.

The windows are not pdp1central's, they stay open when pdp1central exits.
If a program cannot be started, the message line under the top strip reports why, such as
"lxterminal: not found".

The buttons work only while the emulator runs, otherwise they are disabled and the row reads
"pidp1 not running".
Soroban and t30dpy also wait for the emulator to respond since they would close with
nothing to connect to.
Pdp1 monitor needs only the emulator running.

The t30dpy button is disabled while a t30dpy runs.
The emulator sends the display to the last window to connect.
T30dpy will take it from the gui's display window or the browser's display panel,
the line next to the buttons says which one, if either.

Soroban has no indicator, and a second click opens a second terminal.
The typewriter takes one connection at a time, the second terminal's telnet is refused and its
window closes at once.
Once the first terminal is closed, Soroban opens a new one.

**Window colors**

Picks the color scheme (see Colors below).
A click changes the window at once and saves the choice.
When pdp1central.config also changes single colors, a line under the choice says how many were changed.

### The Live tab

Settings the running emulator can take while running.
They are reset to the config file values on the next emulator start unless saved.

**Audio**

Enable or disable audio.
Until a value is read or set or a reload is done,
its values show the pidp1.config file value or the default if not set.
The gain, the cutoff for all channels, the cutoff for each channel 1 to 4,
tuning and sample rate can all be changed.
The last column shows the emulator state for the setting.
Type a value and press Enter or click Set to apply changes.
A value outside its range is not sent, an error message will say what the range is.
The valid ranges are gain 0 to 100, a cutoff 1 to 100000 Hz, tuning 0.001 to 100 (SDL3 only),
sample rate 8000 to 192000.

- Read current values asks the emulator for its settings  and fills the fields.
- CHM filters puts back the Computer History Museum's real PDP-1 filters on all four channels.
- Overflows shows how often the sound clipped, a help when setting the gain.

Setting the cutoff for all channels replaces each channel's cutoff.
A channel set afterwards overrides it for that channel.

Every audio command also applies the audio enabled setting,
read current values and overflows included.

**Save to pidp1.config**

Writes the values set here into pidp1.config the same way the Settings tab does
and does not reload, the emulator already has them.

A cutoff for all channels is saved with the channel lines commented out, since a channel line would override it.
CHM filters comments out all five cutoff lines since those values are the default.
It is refused while the Settings tab has unsaved changes.

When pdp1central reloads the emulator it sends the values set here again.
A start, stop or restart starts the emulator with the config file's values and the values set here are ignored.

**Multiply and divide.**

This shows whether the emulator has the type 10 multiply and divide option on.
It is read every 2 seconds while this tab is shown so a change made elsewhere such as  at the console, with Ctrl-F2
in pdp1_periphES or by a reload is tracked.
The button turns it off or on until the next reload.

The CPU tab's muldiv setting under Settings is the saved value.

### The Microtape tab

A row for each Type 550 drive, 1 to 8, as /opt/pidp1-mods/microtapes.txt lists them,
the tape's file or "empty", and:
- write lock: the drive's WRITE LOCK switch.
  On a drive with a tape a click mounts the same tape
  again with the lock on or off and rewinds it.
  On an empty drive it sets the lock for the next mount.
  A line whose name starts with ./ or ../ is written back with the tape's full path, since mtp
  would take such a name from its own current directory; any other line keeps its name.
- Mount... opens a file dialog.
  Choose an existing tape or type a new name.
  A new tape is blank when it is mounted.
  A name typed with no extension gets .mtp, the microtape image extension; a name with any
  extension is used as typed.
  A tape already on another drive is refused.
  The check resolves a tape rgardless of how its line lists it, a full path or a name relative to
  /opt/pidp1-mods/Microtapes, with or without ./ or ../.
- Mount selected mounts the tape chosen in the tape library below, in the same way.
- Unmount takes the drive's tape out of the mount list.

Pdp1central makes each change with **mtp**.
If mtp fails, the error is shown and the Log tab has what mtp printed.

The table is read back from microtapes.txt so a change made in a terminal with mtp or by
editing the file shows within a second or two.
Comment lines are not shown.
A tape a program mounts itself with the mmt IOT is not in the file and is not shown.
The tab works whether the emulator is running or not.

**The tape library.**

Under the drives, the tapes in /opt/pidp1-mods/Microtapes, then what its index.txt lists (see
Libraries below).
Choose a tape, then Mount selected on a drive's row.
A tape in Microtapes, or under it, is given to mtp by its name relative to Microtapes; any
other by its full path.
Mounting changes only the mount list, as mtp does; no tape file is copied or changed.
A program writing to the tape writes the library's file itself, unless the drive's write lock
is on.

### The Drums tab

The drum images in /opt/pidp1-mods/Drums, then what its index.txt lists, see Libraries below,
with what the image holds as drumlist lists it, e.g.,  Adventure, a Z-machine story,
drumupdater's tracks, file system volumes, or overlays.

- Pick makes the chosen image the drum by setting drumfile in pidp1.config.
  The drum IOT copies the image into /opt/pidp1-mods/pdp23drum, runs using pdp23drum, and copies
  pdp23drum back over the image at each stop, power off and exit, and before another image is
  copied in.
  - When drumfile already lists an image, Pick sets the new one immediately in the configuration file.
    The drum IOT will then handle the update itself.
  - With no drumfile, pdp23drum is the drum, so first:
    1. The drum as it is now is copied to /opt/pidp1-mods/pdp23drum.bak, replacing any prior one;
    2. The tab asks whether to save the current drum to the library first:
       Save as... opens Save drum's dialog and picks once the drum is saved.
       Don't save picks at once, Cancel picks nothing, leaving pdp23drum.bak as-is.
  - With pidp1 running, Pick then reloads the configuration and the drum IOT copies the image.
    With pidp1 stopped, the image is copied in when it next starts.
  - Pick is refused while the Settings tab has unsaved changes since it saves pidp1.config and
    for a path longer than 63 characters or holding a space, which is invalid.
  - An image shorter than a whole drum is fine, the rest of the drum reads as 0.
- Save drum... opens a file dialog in Drums and copies the drum to the chosen file.
  A name with no extension gets .drm.
  All files outside of Drums get index.txt lines so they can be listed.

The tab's last notes show the current drumfile, or say if there is none.

**IMPORTANT!** The image picked is the drum from then on.
What a program writes to the drum is copied back into that image at the next stop.
To keep an image as it is, Save drum... to a new name and pick that.

With no drum file yet, Pick sets drumfile without asking, Save drum has nothing to save.

While pidp1 is running, the tab warns that a program writing the drum during a Save drum can
leave a mix of old and new words in the saved file.
The drum writes pdp23drum a few seconds behind the program, so halt the program first to be sure.

Fast load with overlays writes its tracks onto the drum.
A Pick afterwards replaces them, and a fast load after a Pick writes over part of the image.
Pick first, then load.

### The Disks tab

Lists IBM 1301 disk images in /opt/pidp1-mods/Disk, then what its index.txt lists, see Libraries
below, and the the disk's existing modules, see UsingIBM1301Disk.md.
The modules are the ones pidp1.config sets for the disk IOT:, 2 ibm1301modules by default,
each the file ibm1301file names with %d for the module number, /opt/pidp1-mods/ibm1301m0,
ibm1301m1, etc. by default.
Each module's row shows its file and when it last changed, or "not made yet".
Pick, Save module and Dump module act on the module chosen.
Pick and Save module only copy files, Dump runs bin/dsk1301.

- Pick copies the chosen image onto the chosen module's file.
  1. The image is checked first.
     A file that is not the size of an IBM 1301 image or does not
     begin like one is refused,since the disk IOT would also refuse it.
  2. If the module's file exists, it is copied to its .bak, /opt/pidp1-mods/ibm1301m0.bak for
     module 0, replacing any prior one and the tab asks whether to save the module to the
     library first.
     Save as... opens Save module's dialog first and picks once the module is saved.
     Don't save selects immediately, Cancel picks nothing, leaving the .bak as-is.
  3. The copy is given the module's number in its header as the disk IOT checks it, so any
     image can go onto any module.
     The image in the library is not changed.
  - With pidp1 stopped, the image is copied to a new file that then replaces the module file.
  - With pidp1 running, the image is written over the module's file in place and the disk IOT,
    which keeps the file open, sees the new image immediately with no reload or restart.
- Save module... opens a file dialog in Disk and copies the chosen module to the chosen file.
  A name with no extension gets .dsk.
  All files outside of Disk get index.txt lines so they can be listed.
- Dump shows what is on the disk, as dsk1301 dump prints it, see UsingIBM1301Disk.md.
  Type a cylinder, 0 to 249, and leave Track empty for the cylinder's format, or type one of
  the 40 tracks the cylinder contains, shown next to the fields, for that track's HA2, record
  addresses and records.
  Cylinder 3, for example, holds tracks 120 to 159.
  Dump image dumps the chosen library image.
  Dump module dumps the chosen module's file, the disk the emulator uses.
  The output, or dsk1301's error, takes the place of the two lists and scrolls.
  Close brings the lists back.
  Dump only reads, but a module dumped while a program writes it can show a mix of old and new.

**IMPORTANT!** A module's file is the disk from then on.
What a program writes goes into the module's file, not into the library image it came from.
To keep the module, Save module... to a new name.

While pidp1 is running, the tab warns that a program using the disk, Pick or Save module
copies can see, or leave, a mix of old and new.
Halt the pdp-1 first.

### Libraries

The Microtape, Drums and Disks tabs each list a library: a directory's images, .mtp for
tapes, .drm for drum images, and .dsk for disk images, and its subfolders, then the lines of an
optional index.txt in that directory, one path per line.
- A line is a file or a folder.
  A relative line is taken from the library's directory.
  A line naming a file is listed whatever its extension, so nonstandard extensions can be used.
- Lines starting with # are comments, and blank lines are skipped.
  A path listed more than once is shown only once.
- A folder has a + that opens it to show its images and subfolders, - closes it.
  A folder shows at most 500 entries, saying how many more there are.
- A line whose path does not exist is shown grayed and marked missing so it can be deleted.
- Add file... and Add folder... open a dialog and add the chosen path as a line, relative when
  it is inside the library's directory, creating index.txt if it doesn't exist.
- Delete entry takes the selected entry's line out of index.txt, leaving the file it names.
- For an image in the library's directory or in a subfolder of it that no line names, Delete
  entry deletes the file instead once the tab has asked: Delete file deletes it, Cancel does
  not. A deleted file cannot be recovered.
  An image in use is not deleted, the drum image drumfile names, a disk module's file, a tape
  on a drive.
  An image in a directory other than the library directory cannot be deleted from pdp1central.
- The first change each time pdp1central runs keeps the old file as index.txt.bak.
  Comments, the other lines, and their order are kept as-is.
- A change made to the directory or index.txt outside of pdp1central updates within a second or two.

### The Settings tab

A tab for each group of settings, as in UsingTheConfigFile.md, then:
- Other: settings in pidp1.config that pdp1central does not describe, e.g. for an IOT of your own.

Settings that are no longer used are not shown, UsingTheConfigFile.md lists them.

Each row has:
- the setting's name, hold the mouse over it for a tooltip explaining it.
  A few show a more understandable name, such
  as *audio enabled* for audio; the tooltip gives the name as used in the file.
- its value, a checkbox for on and off, checked when on with what a click does,
  "click to turn off" or "click to turn on", a number or a text field.
  Press Enter or leave the field to set it.
  A setting with a fixed list of values, such as dacroom or plottermodel, has a button for each
  value, click on one to set it.
  A value not in the list, typed into pidp1.config by hand, is shown in a text field so it can be
  corrected.
- a default box, checked means pidp1.config does not set it, the program that reads it uses
  its own default which is shown.
- when a change takes effect.

A changed setting is marked with a \*.
The botom of the table counts the changes by when they take effect.

**Save**

Writes pidp1.config.
Then, if the emulator is running and a change applies on save or
at the next run, pdp1central runs pdp1control reload.
If the hardware panel driver is running and a panel setting changed, it runs pdp1control reloadpanel.
Changes that need a restart are shown with a Restart now button when the emulator is running.

**Revert**

Drops the changes.

When a change takes effect:
- for a save the emulator or the hardware panel driver rereads the file at Save.
- at the next run after save the device's plugin rereads it the next time the pidp1 goes to
  run, a START, or CONTINUE.
- needs a restart, the next time the emulator starts.
- when pdp1_periph restarts, the next time the program that reads it starts.

How pdp1central writes the file:
- Only the edited value changes.
  Comments, the order of the lines and settings it does not know are kept as-is.
- When a setting appears on more than one line, the last one is the one used and pdp1central
  changes that one.
  The earlier ones are commented out with a #.
- Checking the default box comments out the setting's line.
  Unchecking it restores a commented
  "#name=value" line if there is one.
- On and off are written as on and off.
 A number with a fraction is always written with a decimal point.
- The first save each time pdp1central runs keeps the old file as pidp1.config.bak.
- If pidp1.config is changed by some other program while pdp1central is open, it is read again.
  If there are unsaved changes, pdp1central asks whether to read it again or keep the changes.
- If there is no pidp1.config, pdp1central offers to start from pidp1.config.example.

### The Log tab

What the scripts printed, what the command ports answered, and any errors, the last 500 lines.

## The start-time choices file

The interface, t30dpy, Soroban, front panel and USB paper tape choices are kept in
/opt/pidp1-mods/pdp1control.config with lines of the form name=value:

```
interface=web
t30dpy=n
soroban=n
frontpanel=virtual
usbtape=n
```

- interface: gui, web or apps.
  The default is web. apps starts the t30dpy display.
- t30dpy: y or n, start t30dpy with the gui or web front end.
  The default is n.
- soroban: y or n, start the Soroban typewriter terminal with web or apps, not with gui.
  The default is n.
- frontpanel: pidp or virtual.
  The default is virtual.
- usbtape: y or n.
  The default is n.

Lines starting with # are comments.
A missing file or line uses the default.

Pdp1control.sh reads the file each time it runs.
Its commands change it, as pdp1central does.

Commands used are:
```
pdp1control set gui
pdp1control t30dpy y
pdp1control soroban y
pdp1control panel pidp
pdp1control usbtape y
```

## Colors

pdp1central has five built-in color schemes:
- light, the default, a near-white window with dark text.
- pdp1, the colors of the PDP-1 as in the pidp-1 desktop, a light gray window with blue buttons.
- gray, a mid-gray window with black text.
- dark, a dark gray window with light gray text.
- contrast, black and white, with yellow under the mouse.

The choice is kept in /opt/pidp1-mods/pdp1central.config which pdp1central writes when a scheme
is picked on the Control tab.
The same file can change single colors of the chosen scheme, one line each,
in red, green and blue from 0 to 255, with no spaces:
```
scheme=light
# a darker window, and a blue lit indicator
colorWindow=220,220,215
colorLampOn=40,120,255
```

- A missing file or scheme line uses light.
  A scheme name pdp1central does not know uses light also and is noted in the Log tab.
- The color lines apply to whichever scheme is chosen.
- When a name appears on more than one line, the last one is used.
- A name that is not a color, a value that is not three numbers from 0 to 255 or a line that is
  not name=value is noted in the Log tab and ignored, the rest of the file still applies.
- Picking a scheme in the window changes only the scheme line.
  Comments, color lines and their order are kept, and the first change each time pdp1central
  runs keeps the old file as pdp1central.config.bak.
- An edit made to the file while pdp1central is open shows within a second or two.

The color names:

| Name | Colors |
|---|---|
| colorText | text |
| colorWindow | the window |
| colorBorder | the edges of buttons and of the settings and log panes |
| colorButton, colorButtonHover, colorButtonActive | a button, under the mouse, and pressed |
| colorButtonText, colorButtonTextHover, colorButtonTextActive | a button's label, the same three ways |
| colorDisabledButton, colorDisabledText, colorDisabledBorder | a button or box that cannot be used now |
| colorToggle, colorToggleHover | a checkbox or option button, and under the mouse |
| colorToggleCursor, colorToggleCursorHover | its check mark or dot, and under the mouse |
| colorSelect, colorSelectActive | a tab, and the chosen tab |
| colorEdit, colorEditCursor | a text field, and its cursor |
| colorProperty | a number field with arrows |
| colorScrollbar, colorScrollbarCursor, colorScrollbarCursorHover, colorScrollbarCursorActive | a scroll bar, and its handle three ways |
| colorLampOn, colorLampOff | a status light, lit and unlit |
| colorWarning | errors and notes |
| colorChanged | a changed setting's name, and the note after Save |

## Building it

pdp1central is C, using the Nuklear toolkit on SDL2 2.0.18 or later.
Nuklear is included in src/pdp1central, unmodified.

Its file dialogs, for Mount..., Load..., Save punch to..., the Microtape, Drums and Disks tabs, run bin/askfile,
which needs Python 3, and shows yad's file chooser.
Without yad it shows zenity's chooser, and without zenity Python's Tk chooser.
Fast load and the Microtape, Drums and Disks tabs run bin/fastload, bin/ovlload, bin/mtp,
bin/drumlist and bin/dsk1301, which the install builds.
If yad, zenity, Python 3, or its Tk is missing, use:
```
sudo apt install yad zenity python3 python3-tk
```

To build pdp1central, in /pidp1-mods/src/pdp1central:

```
make
```
