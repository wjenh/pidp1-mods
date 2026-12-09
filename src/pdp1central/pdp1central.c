// pdp1central, one desktop window to control the PiDP-1 emulator.
// It shows what is running, starts, stops, restarts and reloads the emulator through
// bin/pdp1control.sh, runs, continues and halts the machine through the emulator's command port,
// keeps the script's start-time choices in pdp1control.config, mounts and
// saves paper tapes, fast loads a tape through fastload, or through ovlload when it has drum
// overlays, mounts microtapes through mtp, picks and saves drum and disk images, turns the
// sound on and off, starts the typewriter, t30dpy and console windows, and edits pidp1.config
// from a schema file that describes every setting.
// Everything that is not drawing is in the core (core.h), this file is the Nuklear front end on SDL2.
// One thread and one event loop: SDL_WaitEventTimeout at 250 ms, the running child polled
// on every pass and process status refreshed once a second.
// Nothing in the loop blocks longer than a command port's timeout.
// Usage: pdp1central [-r root] [-s schema]
//
// 30-Sep-2026 wje (Claude) - written.
// 01-Oct-2026 wje (Claude) - color schemes (style.c), chosen on the Control tab and kept with
//     any overrides in pdp1central.config.
// 01-Oct-2026 wje (Claude) - usage fixes: when a setting applies, checked against its reader; a
//     checkbox says what a click does; schema labels; the live audio control, which sends a
//     command only when clicked; the right button drags the window.
// 02-Oct-2026 wje (Claude) - the "also start t30dpy" choice; fast load; the Microtape tab.
// 06-Oct-2026 wje (Claude) - Save punch to... runs bin/save_ptp.sh
//    "Last saved to:" replaces "Punch file:" and the web note.
// 09-Oct-2026 wje - use the new askfile script to use the much better looking file dialogs
// 14-Oct-2026 wje (Claude) - no Retired tab; the schema's retired settings are shown on no tab.
// 14-Oct-2026 wje (Claude) - the Live tab: gain, cutoffs, tuning and sample rate sent live to the
//     emulator, saved to pidp1.config on request, and multiply and divide read and set.
// 18-Oct-2026 wje (Claude) - fast load runs ovlload for a tape with a .ovl of the same name beside
//     it, or for a .ovl chosen, once their dates agree.
// 23-Oct-2026 wje (Claude) - a relative microtape name is relative to Microtapes/, as the plugin
//     takes it, with . and .. taken out; the write lock keeps the tape of a ./ or ../ line.
// 25-Oct-2026 wje (Claude) - image libraries (library.c): the Drums tab picks and saves drum
//     images, and the Microtape tab mounts a tape from its library; a new tape name gets .mtp.
// 25-Oct-2026 wje (Claude) - the Control tab's Companions row starts the typewriter, t30dpy and
//     the console detached, with the commands of their desktop launchers.
// 30-Oct-2026 wje - add vertical scrolling for small displays
// 06-Nov-2026 wje (Claude) - Run, Continue and Halt set the emulator start, continue, and stop states
//     through the emulator's command port; Reload config is now Reload.
// 07-Nov-2026 wje (Claude) - the "Also launch:" row: t30dpy and Soroban, the typewriter terminal,
//     started by pdp1control.sh; the Companions row's Typewriter is now Soroban.
// 09-Nov-2026 wje - add choice to the schema, clean out unused items, add missing ones.
// 15-Nov-2026 wje - rename the pdp1 emulator start and stop buttons to 'Launch' and 'Terminate'.
// 22-Nov-2026 wje (Claude) - the Drums tab's Pick sets pidp1.config's drumfile, which the drum
//     plugin copies in, instead of copying the image onto pdp23drum.
// 24-Nov-2026 pporch/wje - apply mouse-down delay fix from pporch
// 09-Dec-2026 wje (Claude) - the Disks tab: a library of IBM 1301 disk images in Disk/, Pick
// 09-Dec-2026 wje - disk support added, cleanup, there are no lamps

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <SDL.h>

#include "nuklear.h"
#include "nuklear_sdl_renderer.h"

#include "core.h"
#include "style.h"

#define DEFAULT_ROOT "/opt/pidp1-mods"
#define EMU_PORT 1040           // the emulator's command port
#define FRONT_PORT 1050         // the running front end's command port
#define LOG_LINES 500
#define MAX_OTHER 128           // names in pidp1.config the schema does not have
#define MAX_QUEUE 4             // script commands waiting for the running child
#define MAX_SCHEMES 8           // color schemes the Colors choice lists
#define CHOICE_MAX 32           // values a choice can have: 64 characters of "a,b,..."
#define CHOICE_BUTTONS_MAX 8    // a choice with more values gets a drop-down
#define WINDOW_W 960
#define WINDOW_H 680
#define TITLE_MARGIN 32         // kept above a window that is opened to fit a short screen
#define ROW_H 26
#define AUDIO_RESTORE_MS 1000   // after a reload ends, time for the emulator to take its SIGHUP
#define MULDIV_POLL_MS 2000     // how often the Live tab reads multiply and divide
#define RUN_POLL_MS 1000        // how often the machine's run state is read
#define RUN_AFTER_MS 200        // after Run, Continue or Halt, how soon the state is read again
#define AD1_DEFAULT_PORT 1044   // the debugger link's port when pidp1.config does not set ad1port
#define MT_NAME_MAX 255         // the longest tape path mtp and the plugin take
#define OVL_MAX_SKEW 5          // seconds a tape's and its .ovl's modification times may differ
#define LIB_OPEN_MAX 64         // folders open at once in one library's list
#define LIB_ROW_H 22            // a row of a library's list
#define DRUMLIST_MS 2000        // the longest drumlist may take to list one image
#define DSK1301_MS 5000         // the longest dsk1301 may take to dump a cylinder or a track
#define DUMP_MAX 65536          // dsk1301's output kept: a track is about 260 lines of 90 characters

// What the child slot is doing.
typedef enum
{
    JOB_NONE,
    JOB_SCRIPT,
    JOB_ASK_MOUNT,
    JOB_ASK_PUNCH,
    JOB_ASK_LOAD,
    JOB_ASK_MICROTAPE,
    JOB_ASK_DRUMSAVE,
    JOB_ASK_DISKSAVE,
    JOB_ASK_LIBFILE,
    JOB_ASK_LIBFOLDER,
    JOB_COMMAND
} Job;

// Which program a JOB_COMMAND runs, for what to do when it ends.
typedef enum
{
    CMD_FASTLOAD,
    CMD_OVLLOAD,
    CMD_MOUNT,
    CMD_UNMOUNT,
    CMD_SAVEPUNCH
} Command;

// The machine's state as the emulator's run ? gives it.
typedef enum
{
    RUN_UNKNOWN,                // not read, or an emulator with no run ?
    RUN_POWER_OFF,
    RUN_HALTED,
    RUN_RUNNING
} RunState;

typedef enum
{
    TAB_CONTROL,
    TAB_LIVE,
    TAB_MICROTAPE,
    TAB_DRUMS,
    TAB_DISKS,
    TAB_SETTINGS,
    TAB_LOG,
    TAB_COUNT
} Tab;

// A library as its tab shows it: the list, the folders opened in it, and the entry chosen, kept
// by its path and index.txt line so that it stays chosen when the list is read again.
typedef struct
{
    Library lib;
    char *openP[LIB_OPEN_MAX];
    int openCount;
    char selPath[PATH_MAX];     // "" for none
    int selLine;
    int lastError;              // the index.txt error last reported, so it is logged once
    bool deleteAsking;          // Delete entry's question, whether to delete deletePath, is shown
    char deletePath[PATH_MAX];  // the file in the library folder the question names
} LibView;

// Change counts for the settings footer.
typedef struct
{
    int total;
    int reload;
    int panel;
    int run;
    int restart;
    int program;
    int ignored;
} Changes;

// The groups, in the order of the editor's tabs.
static const char *groupNames[] = { "Debugger", "Throttle", "CPU", "Displays", "Audio", "Devices",
    "Panel", "Timing", "Other" };
#define GROUP_COUNT ((int)(sizeof(groupNames) / sizeof(groupNames[0])))
#define GROUP_OTHER 8

static char rootPath[PATH_MAX];
static char schemaPath[PATH_MAX];
static char configPath[PATH_MAX];
static char examplePath[PATH_MAX];
static char controlPath[PATH_MAX];
static char scriptPath[PATH_MAX];
static char askPath[PATH_MAX];      // bin/askfile, every file dialog
static char fastloadPath[PATH_MAX];
static char ovlloadPath[PATH_MAX];
static char drumPath[PATH_MAX];     // the drum image ovlload writes, and the drum plugin reads
static char drumBakPath[PATH_MAX];  // the drum as it was before the last Pick
static char drumsDir[PATH_MAX];     // the drum images' library
static char drumlistPath[PATH_MAX];
static char diskLibDir[PATH_MAX];   // the disk images' library
static char moduleDefault[PATH_MAX];    // the module files' pattern when pidp1.config sets none
static char dsk1301Path[PATH_MAX];
static char savePunchPath[PATH_MAX];
static char mtpPath[PATH_MAX];
static char t30dpyPath[PATH_MAX];
static char mtListPath[PATH_MAX];
static char microtapeDir[PATH_MAX];
static char tapesDir[PATH_MAX];     // where the paper tape dialogs start
static char fontPath[PATH_MAX];
static char stylePath[PATH_MAX];

static Schema *schemaP;
static ConfFile *diskCfP;       // pidp1.config as on disk
static ConfFile *editCfP;       // the same with the editor's changes
static ConfFile *controlCfP;    // pdp1control.config
static ConfFile *styleCfP;      // pdp1central.config, NULL if it could not be read
static int styleOverrides;      // color overrides it has in effect
static char pendingScheme[CONF_MAX_VALUE + 1];  // chosen in the window, not yet applied
static char otherNames[MAX_OTHER][CONF_MAX_VALUE + 1];
static int otherCount;
static char (*editBufsP)[CONF_MAX_VALUE + 1];   // text fields, one per schema entry then per other name
static int activeEdit = -1;     // the text field being typed in, which must not be refreshed

static char *logLinesP[LOG_LINES];
static int logFirst;
static int logCount;
static char childPartial[1024]; // child output since its last newline
static size_t childPartialLen;

static Job job;
static Uint32 jobStartMs;
static char jobLabel[64];
static char dialogPath[PATH_MAX];   // the last line a file dialog printed
static char *queueP[MAX_QUEUE];
static int queueCount;

static int pdp1Count;
static int panelCount;
static int frontCount;
static int t30Count;
static int usbCount;
static bool portUp;
static Uint32 statusMs;

static char mountedPath[PATH_MAX];  // what pdp1central mounted in the reader, "" if not known
static bool mountKnown;
static char lastMountPath[PATH_MAX];
static char punchPath[PATH_MAX];    // where the punch was last saved, "" if not yet
static char savingPath[PATH_MAX];   // where save_ptp.sh is saving it, while it runs

static Command command;         // the program running, while job is JOB_COMMAND
static int commandDrive;        // the drive mtp is changing
static char commandLast[256];   // the program's last line of output, for an error
static bool commandSawStop;     // fastload said the tape has a stop directive
static bool commandSawOverwrite;    // ovlload said it wrote over another tool's drum track

static char loadPath[PATH_MAX]; // the last tape fast loaded
static char loadOvlPath[PATH_MAX];  // its .ovl, "" if it was loaded without overlays
static int loadResult;          // 0 none yet, 1 started, 2 loaded and not started, 3 failed
static bool loadOverwrote;      // the last load wrote over another tool's drum track

static MtList mtList;           // microtapes.txt as last read
static bool mtListRead;
static nk_bool mtLockNext[MT_DRIVES + 1];   // an empty drive's write lock, for its next mount
static int mtAskDrive;          // the drive the microtape dialog is choosing for

static LibView tapeView;        // Microtapes/, on the Microtape tab
static LibView drumView;        // Drums/, on the Drums tab
static LibView *askViewP;       // the library a dialog is adding to
static bool drumAsking;         // Pick's question, whether to save the drum first, is shown
static char drumPickPath[PATH_MAX];     // the image Pick puts on the drum
static bool drumPickAfterSave;  // the drum dialog was opened by Pick's question, which picks once saved
static char drumHolds[4096];    // drumlist's output for drumHoldsPath
static char drumHoldsPath[PATH_MAX];    // the image drumHolds is for, "" for none
static struct timespec drumHoldsMtime;  // its modification time then, so a change lists it again
static LibView diskView;        // Disk/, on the Disks tab
static int moduleChosen;        // the module the Disks tab's Pick and Save module act on
static bool diskAsking;         // Pick's question, whether to save the module first, is shown
static char diskPickPath[PATH_MAX];     // the image Pick copies onto a module
static int diskPickModule;      // and the module
static int diskSaveModule;      // the module the disk dialog saves
static bool diskPickAfterSave;  // the disk dialog was opened by Pick's question, which picks once saved
static char dumpCyl[8];         // the Disks tab's dump fields, as typed
static char dumpTrack[8];
static bool dumpOpen;           // the dump's panel is shown in place of the lists
static bool dumpScrollTop;      // a new dump, so its panel starts at the top
static char dumpTitle[PATH_MAX + 64];   // what was dumped, the panel's heading
static char dumpText[DUMP_MAX]; // dsk1301's output, or why there is none

static int audioState = -1;     // the live audio the last click's reply gave: 1 on, 0 off, -1 not known
static int audioRestore = -1;   // the state to put back after a pdp1control reload, -1 for none
static Uint32 audioRestoreMs;   // when that reload ended, 0 while it runs

// The Live tab's audio values: the pidp1.config name, which is also the schema's, the row's
// label, and the word of the audio command that sets it.
typedef struct
{
    const char *nameP;
    const char *labelP;
    const char *wordP;
} LiveValue;

static const LiveValue liveValues[] = {
    { "gain", "Gain", "gain" },
    { "cutoff", "Cutoff, all channels", "cutoff" },
    { "cutoff1", "Cutoff, channel 1", "cutoff1" },
    { "cutoff2", "Cutoff, channel 2", "cutoff2" },
    { "cutoff3", "Cutoff, channel 3", "cutoff3" },
    { "cutoff4", "Cutoff, channel 4", "cutoff4" },
    { "tuning", "Tuning", "tuning" },
    { "samplerate", "Sample rate", "rate" }
};
#define LIVE_COUNT ((int)(sizeof(liveValues) / sizeof(liveValues[0])))
#define LIVE_GAIN 0
#define LIVE_CUTOFF 1           // the all-channels cutoff; channels 1 to 4 are the next four rows
#define LIVE_TUNING 6
#define LIVE_RATE 7

static char liveText[LIVE_COUNT][CONF_MAX_VALUE + 1];   // each row's field
static bool liveFileRow[LIVE_COUNT];    // the field shows pidp1.config's value, and follows the file
static char liveNote[LIVE_COUNT][160];  // where the field's value came from, or the last reply
static char liveSent[LIVE_COUNT][CONF_MAX_VALUE + 1];   // what a Set sent this emulator, "" if nothing
static bool liveChm;            // CHM filters was sent this emulator, and no all-channels Set since
static bool liveRead;           // the fields were filled from the emulator's reply to a query
static int liveActive = -1;     // the field being typed in, which a refill leaves alone
static bool liveRestore;        // send the values set here again once the running reload ends
static char overflowNote[160];  // the last reply to audio overflow

static int muldivState = -1;    // multiply and divide as the last read gave it: 1 on, 0 off, -1 not known
static Uint32 muldivMs;         // when it was last read, 0 to read it at once

static RunState runState = RUN_UNKNOWN;
static Uint32 runMs;            // when the run state was last read, 0 to read it at once

static Tab tab = TAB_CONTROL;
static float tabHeight[TAB_COUNT];      // the height each tab's rows took when last drawn
static bool redrawNow;                  // a tab just changed sides of the fit, so don't wait for an event
static int group;
static bool diskConflict;       // pidp1.config changed on disk while there are unsaved edits
static char savedNote[512];     // after a save: what still needs a restart
static bool savedNeedsRestart;
static char statusNote[256];    // the last error, shown in the top strip until the next action
static unsigned statusSeq;      // counts the errors shown, so an action keeps the error it raised
static bool exitPending;        // leave once the running child and the queue are done
static bool exitNow;

// Add a line to the log tab, with the time; the oldest line goes once there are LOG_LINES.
static void
appLog(const char *fmtP, ...)
{
va_list ap;
time_t now;
struct tm tmNow;
char text[1200];
size_t len;
int slot;

    now = time(NULL);
    localtime_r(&now, &tmNow);
    len = strftime(text, sizeof(text), "%H:%M:%S ", &tmNow);
    va_start(ap, fmtP);
    vsnprintf(text + len, (sizeof(text) - len), fmtP, ap);
    va_end(ap);

    if( logCount == LOG_LINES )
    {
        free(logLinesP[logFirst]);
        logLinesP[logFirst] = NULL;
        logFirst = ((logFirst + 1) % LOG_LINES);
        logCount--;
    }

    slot = ((logFirst + logCount) % LOG_LINES);
    logLinesP[slot] = strdup(text);
    logCount++;
}

// Log an error and show it in the top strip until the next click or key press.
static void
appError(const char *fmtP, ...)
{
va_list ap;

    va_start(ap, fmtP);
    vsnprintf(statusNote, sizeof(statusNote), fmtP, ap);
    va_end(ap);
    statusSeq++;
    appLog("%s", statusNote);
}

// Build <root>/<tail> into outP.
// Returns false if the path does not fit.
static bool
rootJoin(char *outP, const char *tailP)
{
    return( snprintf(outP, PATH_MAX, "%s/%s", rootPath, tailP) < PATH_MAX );
}

// Whether two values from confGet differ, where NULL means no active line.
static bool
valuesDiffer(const char *aP, const char *bP)
{
    if( !aP || !bP )
    {
        return(aP != bP);
    }

    return(strcmp(aP, bP) != 0);
}

// The value confGet returns is overwritten by the next call on the same file, so copy it.
static const char *
getValue(ConfFile *cfP, const char *nameP, char *bufP)
{
const char *valueP;

    if( !(valueP = confGet(cfP, nameP)) )
    {
        return(NULL);
    }

    snprintf(bufP, (CONF_MAX_VALUE + 1), "%s", valueP);
    return(bufP);
}

// A start-time choice from pdp1control.config, or the script's default for it, copied into bufP
// (CONF_MAX_VALUE + 1 bytes), since confGet's result lasts only until its next call.
static const char *
controlChoice(const char *nameP, const char *defaultP, char *bufP)
{
    if( !controlCfP || !getValue(controlCfP, nameP, bufP) )
    {
        snprintf(bufP, (CONF_MAX_VALUE + 1), "%s", defaultP);
    }

    return(bufP);
}

// Rebuild the list of names pidp1.config sets that the schema does not have, and size the text
// field buffers to match.
static void
refreshOtherNames(void)
{
char names[MAX_OTHER * 2][CONF_MAX_VALUE + 1];
int count, i;

    count = confNames(editCfP, names, (MAX_OTHER * 2));
    otherCount = 0;
    for( i = 0; (i < count) && (otherCount < MAX_OTHER); i++ )
    {
        if( !schemaFind(schemaP, names[i]) )
        {
            strcpy(otherNames[otherCount++], names[i]);
        }
    }

    free(editBufsP);
    editBufsP = calloc((schemaP->count + MAX_OTHER), sizeof(*editBufsP));
    activeEdit = -1;
}

// Load pidp1.config from disk, dropping any unsaved edits.
static void
loadConfig(void)
{
ConfFile *newP;

    if( !(newP = confLoad(configPath)) )
    {
        appError("cannot read %s: %s", configPath, strerror(errno));
        return;
    }

    confFree(diskCfP);
    confFree(editCfP);
    diskCfP = newP;
    editCfP = confCopy(diskCfP);
    diskConflict = false;
    refreshOtherNames();
}

// Read pdp1central.config and use its colors. A file that cannot be read leaves the colors as
// they are and is not watched, so the error is not repeated every second.
static void
loadStyle(struct nk_context *ctxP)
{
ConfFile *newP;
int error;

    newP = confLoad(stylePath);
    error = errno;
    confFree(styleCfP);
    if( !(styleCfP = newP) )
    {
        appError("cannot read %s: %s; the colors stay as they are", stylePath, strerror(error));
        return;
    }

    styleOverrides = styleLoad(ctxP, styleCfP, appLog);
}

// Make a scheme the one in use, and write it to pdp1central.config at once. The file's other
// lines are kept as they are, and its overrides still apply.
static void
setScheme(struct nk_context *ctxP, const char *nameP)
{
ConfFile *newP;

    if( !styleCfP || confChangedOnDisk(styleCfP) )
    {
        if( !(newP = confLoad(stylePath)) )
        {
            appError("cannot read %s", stylePath);
            return;
        }
        confFree(styleCfP);
        styleCfP = newP;
    }

    if( !confSet(styleCfP, "scheme", nameP) || !confSave(styleCfP) )
    {
        appError("%s: %s", stylePath, styleCfP->errorText);
        return;
    }

    appLog("%s: scheme=%s", stylePath, nameP);
    styleOverrides = styleLoad(ctxP, styleCfP, appLog);
}

// Count the editor's unsaved changes, by when each takes effect.
static Changes
countChanges(void)
{
Changes changes;
const SchemaEntry *entryP;
char diskBuf[CONF_MAX_VALUE + 1];
char editBuf[CONF_MAX_VALUE + 1];
const char *diskP, *editP;
int i;

    memset(&changes, 0, sizeof(changes));
    for( i = 0; i < (schemaP->count + otherCount); i++ )
    {
        entryP = ((i < schemaP->count)?&schemaP->entriesP[i]:NULL);
        diskP = getValue(diskCfP, (entryP?entryP->name:otherNames[i - schemaP->count]), diskBuf);
        editP = getValue(editCfP, (entryP?entryP->name:otherNames[i - schemaP->count]), editBuf);
        if( !valuesDiffer(diskP, editP) )
        {
            continue;
        }

        changes.total++;
        if( !entryP )
        {
            changes.restart++;      // a setting no schema line describes: only a restart is sure
        }
        else if( entryP->sticky && !editP )
        {
            changes.restart++;      // its reader keeps the old value when the line goes
        }
        else if( entryP->applies == APPLIES_RELOAD )
        {
            changes.reload++;
        }
        else if( entryP->applies == APPLIES_PANEL )
        {
            changes.panel++;
        }
        else if( entryP->applies == APPLIES_RUN )
        {
            changes.run++;
        }
        else if( entryP->applies == APPLIES_RESTART )
        {
            changes.restart++;
        }
        else if( entryP->applies == APPLIES_PROGRAM )
        {
            changes.program++;
        }
        else
        {
            changes.ignored++;
        }
    }

    return(changes);
}

// Show pidp1.config's value for a Live tab row, as saved, or the schema's default, and let the
// field follow the file until it is typed in, read or Set.
static void
liveFromFile(int i)
{
char buf[CONF_MAX_VALUE + 1];
const SchemaEntry *entryP;

    liveFileRow[i] = true;
    entryP = schemaFind(schemaP, liveValues[i].nameP);
    if( diskCfP && getValue(diskCfP, liveValues[i].nameP, buf) )
    {
        snprintf(liveText[i], sizeof(liveText[i]), "%s", buf);
        snprintf(liveNote[i], sizeof(liveNote[i]), "from pidp1.config");
    }
    else if( entryP && strcmp(entryP->defaultText, "-") )
    {
        snprintf(liveText[i], sizeof(liveText[i]), "%s", entryP->defaultText);
        snprintf(liveNote[i], sizeof(liveNote[i]), "the default; pidp1.config does not set it");
    }
    else
    {
        liveText[i][0] = '\0';
        snprintf(liveNote[i], sizeof(liveNote[i]), "%s", ((i == LIVE_CUTOFF) ?
            "pidp1.config does not set it; each channel has its own" :
            "pidp1.config does not set it; the all-channels cutoff, or the CHM filter's"));
    }
}

// Forget what was set here, when a new emulator starts with the file's values.
static void
liveForget(void)
{
int i;

    for( i = 0; i < LIVE_COUNT; i++ )
    {
        liveSent[i][0] = '\0';
        liveFromFile(i);
    }
    liveChm = false;
    liveRead = false;
    liveRestore = false;
    overflowNote[0] = '\0';
}

// Whether anything was set here since the emulator started: a value, or the CHM filters.
static bool
liveAnySet(void)
{
int i;

    for( i = 0; i < LIVE_COUNT; i++ )
    {
        if( liveSent[i][0] )
        {
            return(true);
        }
    }

    return(liveChm);
}

// Queue a pdp1control.sh command; it runs when the child slot is free.
static void
queueScript(const char *commandP)
{
    if( queueCount < MAX_QUEUE )
    {
        queueP[queueCount++] = strdup(commandP);
    }
}

// Start the next queued script command, if the child slot is free.
static void
startQueued(void)
{
char *argv[4];
char *commandP;
int i;

    if( (job != JOB_NONE) || (queueCount == 0) )
    {
        return;
    }

    commandP = queueP[0];
    for( i = 1; i < queueCount; i++ )
    {
        queueP[i - 1] = queueP[i];
    }
    queueCount--;

    argv[0] = "/bin/bash";
    argv[1] = scriptPath;
    argv[2] = commandP;
    argv[3] = NULL;
    if( !childStart(argv) )
    {
        appError("cannot run %s %s", scriptPath, commandP);
    }
    else
    {
        job = JOB_SCRIPT;
        jobStartMs = SDL_GetTicks();
        snprintf(jobLabel, sizeof(jobLabel), "pdp1control %s", commandP);
        appLog("running %s", jobLabel);

        // A reload sets the emulator's live audio back to pidp1.config's, so the state and the
        // Live tab's values from before it are put back once it is done (pollAudio).
        if( !strcmp(commandP, "reload") && ((audioState >= 0) || liveAnySet()) )
        {
            audioRestore = audioState;
            liveRestore = liveAnySet();
            audioRestoreMs = 0;
        }
        else if( !strcmp(commandP, "start") || !strcmp(commandP, "stop") || !strcmp(commandP, "restart") )
        {
            // A start, stop or restart makes a new emulator, with the file's audio.
            audioState = -1;
            liveForget();
        }
    }

    free(commandP);
}

// Whether a job is a file dialog.
static bool
isDialog(Job which)
{
    return( (which == JOB_ASK_MOUNT) || (which == JOB_ASK_PUNCH) || (which == JOB_ASK_LOAD) ||
        (which == JOB_ASK_MICROTAPE) || (which == JOB_ASK_DRUMSAVE) || (which == JOB_ASK_DISKSAVE) ||
        (which == JOB_ASK_LIBFILE) || (which == JOB_ASK_LIBFOLDER) );
}

// Run the file dialog helper as the child, so the window keeps drawing while it is open. Its
// mode picks the dialog: an existing tape, a file to save to, a microtape old or new, or a file
// or folder for a library (askViewP's).
static void
startDialog(Job which)
{
char *argv[6];
const char *labelP;

    argv[0] = "/usr/bin/env";
    argv[1] = "python3";
    argv[2] = askPath;
    argv[4] = tapesDir;                 // where it starts
    argv[5] = NULL;
    if( which == JOB_ASK_PUNCH )
    {
        argv[3] = "punch";
        labelP = "choosing where to save the punch";
    }
    else if( which == JOB_ASK_MICROTAPE )
    {
        argv[3] = "microtape";
        argv[4] = microtapeDir;
        labelP = "choosing a microtape";
    }
    else if( which == JOB_ASK_LOAD )
    {
        argv[3] = "load";
        labelP = "choosing a tape to fast load";
    }
    else if( which == JOB_ASK_DRUMSAVE )
    {
        argv[3] = "drum";
        argv[4] = drumsDir;
        labelP = "choosing where to save the drum";
    }
    else if( which == JOB_ASK_DISKSAVE )
    {
        argv[3] = "disk";
        argv[4] = diskLibDir;
        labelP = "choosing where to save the module";
    }
    else if( which == JOB_ASK_LIBFILE )
    {
        argv[3] = "libfile";
        argv[4] = askViewP->lib.dirP;
        labelP = "choosing a file for the library";
    }
    else if( which == JOB_ASK_LIBFOLDER )
    {
        argv[3] = "libfolder";
        argv[4] = askViewP->lib.dirP;
        labelP = "choosing a folder for the library";
    }
    else
    {
        argv[3] = "mount";
        labelP = "choosing a tape";
    }

    dialogPath[0] = '\0';
    if( !childStart(argv) )
    {
        appError("cannot run %s", argv[2]);
        return;
    }

    job = which;
    jobStartMs = SDL_GetTicks();
    snprintf(jobLabel, sizeof(jobLabel), "%s", labelP);
}

// Run a program (fastload, mtp, save_ptp.sh) as the child, with its own arguments; commandEnded() acts on
// its end. The command line is logged.
// Returns false if it could not be started.
static bool
startCommand(char *argvP[], Command which, int drive, const char *labelP)
{
char line[1024];
size_t len;
int i;

    len = 0;
    line[0] = '\0';
    for( i = 0; argvP[i] && (len < sizeof(line)); i++ )
    {
        len += snprintf(line + len, (sizeof(line) - len), "%s%s", (i?" ":""), argvP[i]);
    }

    if( !childStart(argvP) )
    {
        appError("cannot run %s", argvP[0]);
        return(false);
    }

    job = JOB_COMMAND;
    command = which;
    commandDrive = drive;
    commandLast[0] = '\0';
    commandSawStop = false;
    commandSawOverwrite = false;
    jobStartMs = SDL_GetTicks();
    snprintf(jobLabel, sizeof(jobLabel), "%s", labelP);
    appLog("running %s", line);
    return(true);
}

// Send a tape command, to the front end or else straight to the emulator, and log the result.
// Returns true if something took it.
static bool
sendTape(const char *lineP)
{
char reply[1024];
int result;

    result = tapeCommand(FRONT_PORT, EMU_PORT, lineP, reply, sizeof(reply));
    if( result == FRONT_PORT )
    {
        appLog("sent \"%s\" to the front end on %d", lineP, FRONT_PORT);
        return(true);
    }

    if( result == EMU_PORT )
    {
        appLog("no front end on %d; sent \"%s\" to the emulator on %d: %s", FRONT_PORT, lineP, EMU_PORT, reply);
        return(true);
    }

    appError("\"%s\" not sent: %s", lineP, ((result == -1)?"the emulator is not running" :
        ((result == -2)?"no answer":"port error")));
    return(false);
}

// Check a path from a file dialog: absolute, and with nothing the command ports split on.
static bool
tapePathOk(const char *pathP)
{
    if( pathP[0] != '/' )
    {
        appError("not sent: \"%s\" is not an absolute path", pathP);
        return(false);
    }

    if( strpbrk(pathP, " \t") )
    {
        appError("not sent: the command ports split a path at spaces; rename \"%s\"", pathP);
        return(false);
    }

    return(true);
}

// Mount a reader tape and remember it.
static void
mountTape(const char *pathP)
{
char line[PATH_MAX + 4];
char path[PATH_MAX];

    // Remount passes lastMountPath itself, and snprintf into its own source empties it.
    snprintf(path, sizeof(path), "%s", pathP);
    if( !tapePathOk(path) )
    {
        return;
    }

    snprintf(line, sizeof(line), "r %s", path);
    if( sendTape(line) )
    {
        snprintf(mountedPath, sizeof(mountedPath), "%s", path);
        snprintf(lastMountPath, sizeof(lastMountPath), "%s", path);
        mountKnown = true;
    }
}

// The port the emulator's debugger link listens on, from pidp1.config as saved, read the way
// the emulator reads it (configPort in src/pdp1/ad1server.c): no line gives
// 1044; off, no, n, false or 0 close the link; on, yes, y, true and anything that is not a
// port give 1044.
// Returns the port, or 0 when the link is off.
static int
ad1Port(void)
{
char buf[CONF_MAX_VALUE + 1];
const char *valueP;
int port;

    if( !diskCfP || !(valueP = getValue(diskCfP, "ad1port", buf)) )
    {
        return(AD1_DEFAULT_PORT);
    }

    if( !strcmp(valueP, "off") || !strcmp(valueP, "no") || !strcmp(valueP, "n") || !strcmp(valueP, "false") )
    {
        return(0);
    }

    if( strspn(valueP, "-0123456789.") != strlen(valueP) )
    {
        return(AD1_DEFAULT_PORT);
    }

    port = atoi(valueP);
    return( ((port < 0) || (port > 65535))?AD1_DEFAULT_PORT:port );
}

// Why fast load cannot be used now, or NULL if it can. The debugger port is never probed: the
// emulator takes one debugger client, and a probe holding that slot for a moment would turn
// away an ad1 or fastload arriving then, so an ad1 already attached is fastload's own error.
static const char *
fastLoadBlocked(void)
{
    if( pdp1Count == 0 )
    {
        return("pidp1 not running");
    }

    if( ad1Port() == 0 )
    {
        return("ad1port is off in pidp1.config");
    }

    return(NULL);
}

// The last part of a path.
static const char *
baseName(const char *pathP)
{
const char *slashP;

    slashP = strrchr(pathP, '/');
    return( slashP?(slashP + 1):pathP );
}

// Whether pathP names a regular file, its modification time to *mtimeP.
static bool
fileTime(const char *pathP, time_t *mtimeP)
{
struct stat st;

    if( (stat(pathP, &st) != 0) || !S_ISREG(st.st_mode) )
    {
        return(false);
    }

    *mtimeP = st.st_mtime;
    return(true);
}

// Pair a file chosen to load with its drum overlays. A chosen prog.ovl loads prog.rim, else
// prog.bin, beside it, as ovlload looks for them; any other file loads itself, with prog.ovl if
// that is beside it. The two must have been made together, which is judged by their dates, so a
// .ovl left beside a tape from an older build is not loaded with it.
// tapeP gets the tape and ovlP the .ovl, "" for none, each PATH_MAX long.
// Returns NULL, or why it cannot be loaded, in whyP.
static const char *
pairOverlays(const char *fileP, char *tapeP, char *ovlP, char *whyP, size_t whySize)
{
char baseP[PATH_MAX];
const char *dotP;
time_t tapeTime, ovlTime;
double apart;
size_t len;

    // The name without its suffix; a dot before the last slash is a directory's.
    dotP = strrchr(baseName(fileP), '.');
    len = (dotP?(size_t)(dotP - fileP):strlen(fileP));
    if( (len + 5) > sizeof(baseP) )
    {
        snprintf(whyP, whySize, "the path is too long");
        return(whyP);
    }

    memcpy(baseP, fileP, len);
    baseP[len] = '\0';
    if( dotP && !strcmp(dotP, ".ovl") )
    {
        snprintf(ovlP, PATH_MAX, "%s", fileP);
        strcpy(tapeP, baseP);
        strcpy((tapeP + len), ".rim");
        if( !fileTime(tapeP, &tapeTime) )
        {
            strcpy((tapeP + len), ".bin");
            if( !fileTime(tapeP, &tapeTime) )
            {
                snprintf(whyP, whySize, "no %.100s.rim or %.100s.bin beside %.100s", baseName(baseP), baseName(baseP),
                    baseName(fileP));
                return(whyP);
            }
        }
    }
    else
    {
        snprintf(tapeP, PATH_MAX, "%s", fileP);
        strcpy(ovlP, baseP);
        strcpy((ovlP + len), ".ovl");
        if( !fileTime(ovlP, &ovlTime) )
        {
            ovlP[0] = '\0';
            return(NULL);
        }

        if( !fileTime(tapeP, &tapeTime) )
        {
            snprintf(whyP, whySize, "%.100s is not a file", baseName(tapeP));
            return(whyP);
        }
    }

    if( !fileTime(ovlP, &ovlTime) )
    {
        snprintf(whyP, whySize, "%.100s is not a file", baseName(ovlP));
        return(whyP);
    }

    apart = fabs(difftime(tapeTime, ovlTime));
    if( apart > OVL_MAX_SKEW )
    {
        snprintf(whyP, whySize, "%.100s and %.100s were made %.0f seconds apart; assemble again", baseName(tapeP),
            baseName(ovlP), apart);
        return(whyP);
    }

    return(NULL);
}

// Load a tape into the running pdp-1 and start it: with ovlload, writing its overlays to the
// drum first, when it has a .ovl, else with fastload.
static void
fastLoad(const char *fileP)
{
char hostPort[32];
char why[512];
char tape[PATH_MAX];
char ovl[PATH_MAX];
char *argv[10];
const char *whyP;

    if( fileP[0] != '/' )
    {
        appError("not loaded: \"%s\" is not an absolute path", fileP);
        return;
    }

    if( (whyP = fastLoadBlocked()) )
    {
        appError("not loaded: %s", whyP);   // it changed while the dialog was open
        return;
    }

    if( (whyP = pairOverlays(fileP, tape, ovl, why, sizeof(why))) )
    {
        appError("not loaded: %s", whyP);
        return;
    }

    if( ovl[0] && (access(ovlloadPath, X_OK) != 0) )
    {
        appError("not loaded: bin/ovlload is not installed");
        return;
    }

    // fastload's and ovlload's own default is 1044 whatever ad1port says, so the port is always
    // given. ovlload is given the tape whose date was checked, and the root's drum.
    snprintf(hostPort, sizeof(hostPort), "127.0.0.1:%d", ad1Port());
    snprintf(loadPath, sizeof(loadPath), "%s", tape);
    snprintf(loadOvlPath, sizeof(loadOvlPath), "%s", ovl);
    if( ovl[0] )
    {
        argv[0] = ovlloadPath;
        argv[1] = "-y";
        argv[2] = "-h";
        argv[3] = hostPort;
        argv[4] = "-i";
        argv[5] = drumPath;
        argv[6] = "-t";
        argv[7] = loadPath;
        argv[8] = loadOvlPath;
        argv[9] = NULL;
        startCommand(argv, CMD_OVLLOAD, 0, "load with overlays");
        return;
    }

    argv[0] = fastloadPath;
    argv[1] = "-y";
    argv[2] = "-h";
    argv[3] = hostPort;
    argv[4] = loadPath;
    argv[5] = NULL;
    startCommand(argv, CMD_FASTLOAD, 0, "fast load");
}

// Save what was punched since the last save to fileP with save_ptp.sh, which finds whoever
// holds the punch (the emulator, pdp1_periphES or tapevis, the browser) and says on its last
// line why it could not. Sending "p FILE" ourselves meant something different under each
// interface, and nothing at all under web.
static void
savePunch(const char *fileP)
{
char *argv[4];

    if( fileP[0] != '/' )
    {
        appError("punch not saved: \"%s\" is not an absolute path", fileP);
        return;
    }

    snprintf(savingPath, sizeof(savingPath), "%s", fileP);
    argv[0] = "/bin/bash";
    argv[1] = savePunchPath;
    argv[2] = savingPath;
    argv[3] = NULL;
    startCommand(argv, CMD_SAVEPUNCH, 0, "saving the punch");
}

// A tape path as the Microtape plugin resolves it, into outP (PATH_MAX bytes): a relative one is
// relative to the root's Microtapes/. With . and .. taken out, so two spellings of one file
// compare equal.
// Returns false if it does not fit.
static bool
tapeFullPath(const char *pathP, char *outP)
{
char joined[PATH_MAX];
int len;

    if( pathP[0] == '/' )
    {
        len = snprintf(joined, sizeof(joined), "%s", pathP);
    }
    else
    {
        len = snprintf(joined, sizeof(joined), "%s/%s", microtapeDir, pathP);
    }

    if( (len < 0) || (len >= (int)sizeof(joined)) )
    {
        return(false);
    }

    pathCollapse(joined, outP);
    return(true);
}

// The drive, other than drive, whose microtapes.txt entry names the same file as pathP: the
// plugin refuses a file already on another drive, since each would write back its own copy.
// Returns that drive, or 0 for none.
static int
tapeElsewhere(int drive, const char *pathP)
{
char want[PATH_MAX], have[PATH_MAX];
char wantReal[PATH_MAX], haveReal[PATH_MAX];
bool real;
int d;

    if( !tapeFullPath(pathP, want) )
    {
        return(0);              // longer than any path the plugin takes
    }

    real = (realpath(want, wantReal) != NULL);
    for( d = 1; d <= MT_DRIVES; d++ )
    {
        if( (d == drive) || !mtList.path[d][0] || !tapeFullPath(mtList.path[d], have) )
        {
            continue;
        }

        if( !strcmp(want, have) || (real && realpath(have, haveReal) && !strcmp(wantReal, haveReal)) )
        {
            return(d);
        }
    }

    return(0);
}

// The write lock a drive's next mount uses: the one its line has, or for an empty drive the
// one its checkbox was set to.
static bool
microtapeLock(int drive)
{
    return( mtList.spec[drive][0]?mtList.locked[drive]:mtLockNext[drive] );
}

// Mount fileP on a microtape drive with mtp, which rewrites the drive's line in
// microtapes.txt; the emulator mounts it at its next mse. chosen is true for a file from the
// dialog, which is logged as an existing tape or a new one.
static void
mountMicrotape(int drive, const char *fileP, bool locked, bool chosen)
{
char spec[MT_SPEC_MAX];
char driveText[8];
char label[64];
char full[PATH_MAX];
char *argv[6];
size_t len;
int other;

    // What mtp refuses (Tools/TapeUtils/mtp.c, checkName), refused here with a reason.
    len = strlen(fileP);
    if( (len == 0) || (len > MT_NAME_MAX) || strpbrk(fileP, "\r\n") || (fileP[0] == ' ') ||
        (fileP[0] == '\t') || (fileP[len - 1] == ' ') || (fileP[len - 1] == '\t') )
    {
        appError("drive %d: not mounted: mtp does not take \"%s\"", drive, fileP);
        return;
    }

    if( (other = tapeElsewhere(drive, fileP)) )
    {
        appError("drive %d: not mounted: %s is on drive %d", drive, fileP, other);
        return;
    }

    if( chosen && tapeFullPath(fileP, full) )
    {
        appLog("drive %d: %s, %s", drive, fileP, (access(full, F_OK)?"a new blank tape, made when it is first used" :
            "an existing tape"));
    }

    snprintf(spec, sizeof(spec), "%s%s", fileP, (locked?",locked":""));
    snprintf(driveText, sizeof(driveText), "%d", drive);
    snprintf(label, sizeof(label), "mounting a tape on drive %d", drive);
    argv[0] = mtpPath;
    argv[1] = "-f";
    argv[2] = mtListPath;
    argv[3] = driveText;
    argv[4] = spec;
    argv[5] = NULL;
    startCommand(argv, CMD_MOUNT, drive, label);
}

// Mount a drive's tape again, write-locked if locked is true. A ./ or ../ name is relative
// to Microtapes/ in the list but to the current directory for mtp, so it is passed as its full
// path, which keeps the tape; any other name is passed as the list has it.
static void
remountMicrotape(int drive, bool locked)
{
char full[PATH_MAX];
const char *nameP;

    nameP = mtList.path[drive];
    if( (strncmp(nameP, "./", 2) == 0) || (strncmp(nameP, "../", 3) == 0) )
    {
        if( !tapeFullPath(nameP, full) )
        {
            appError("drive %d: not mounted: the full path of \"%s\" is too long", drive, nameP);
            return;
        }
        nameP = full;
    }

    mountMicrotape(drive, nameP, locked, false);
}

// Unmount a microtape drive with mtp, which removes the drive's line from microtapes.txt.
static void
unmountMicrotape(int drive)
{
char driveText[8];
char label[64];
char *argv[6];

    snprintf(driveText, sizeof(driveText), "%d", drive);
    snprintf(label, sizeof(label), "unmounting drive %d", drive);
    argv[0] = mtpPath;
    argv[1] = "-f";
    argv[2] = mtListPath;
    argv[3] = "-u";
    argv[4] = driveText;
    argv[5] = NULL;
    startCommand(argv, CMD_UNMOUNT, drive, label);
}

// Act on the end of a program startCommand() ran. Only the exit status says whether it
// worked; its output is in the log.
static void
commandEnded(int status)
{
    appLog("%s finished, status %d", jobLabel, status);
    if( (command == CMD_FASTLOAD) || (command == CMD_OVLLOAD) )
    {
        // ovlload warns of a track it wrote over even when the load then fails.
        loadOverwrote = commandSawOverwrite;
        if( status == 0 )
        {
            loadResult = (commandSawStop?2:1);
        }
        else
        {
            loadResult = 3;
            if( commandLast[0] )
            {
                appError("%s failed: %s", jobLabel, commandLast);
            }
            else
            {
                appError("%s failed, status %d", jobLabel, status);
            }
        }
    }
    else if( command == CMD_SAVEPUNCH )
    {
        // The script's own line, already in the log, says how much was saved and by whom.
        if( status == 0 )
        {
            snprintf(punchPath, sizeof(punchPath), "%s", savingPath);
        }
        else if( commandLast[0] )
        {
            appError("punch not saved: %s", commandLast);
        }
        else
        {
            appError("punch not saved: save_ptp.sh failed, status %d", status);
        }
    }
    else if( status == 0 )
    {
        appLog("drive %d: microtapes.txt changed; the emulator %s at its next mse", commandDrive,
            ((command == CMD_MOUNT)?"mounts the tape":"unmounts the drive"));
    }
    else
    {
        appError("drive %d: tape could not be %s", commandDrive, ((command == CMD_MOUNT)?"mounted":"unmounted"));
    }
}

// Read microtapes.txt again if it changed, or for the first time.
static void
refreshMicrotapes(void)
{
int before;

    if( mtListRead && !mtListChanged(mtListPath, &mtList) )
    {
        return;
    }

    before = (mtListRead?mtList.error:0);
    mtListRead = true;
    if( !mtListLoad(mtListPath, &mtList) && (mtList.error != before) )
    {
        appError("%s could not be listed: %s", mtListPath, strerror(mtList.error));
    }
}

// List a library again, as its folder, its index.txt and its opened folders now are. An
// index.txt that cannot be read is reported once, until it can be or the reason changes.
static void
refreshLibrary(LibView *viewP)
{
    if( !libLoad(&viewP->lib, viewP->openP, viewP->openCount) && (viewP->lib.error != viewP->lastError) )
    {
        appError("%s could not be read: %s", viewP->lib.indexP, strerror(viewP->lib.error));
    }
    viewP->lastError = viewP->lib.error;
}

// The library's chosen entry, as listed now, or NULL if nothing is chosen or it is gone.
static const LibEntry *
selectedEntry(const LibView *viewP)
{
int i;

    if( !viewP->selPath[0] )
    {
        return(NULL);
    }

    for( i = 0; i < viewP->lib.count; i++ )
    {
        if( (viewP->lib.entriesP[i].line == viewP->selLine) && !strcmp(viewP->lib.entriesP[i].pathP, viewP->selPath) )
        {
            return(&viewP->lib.entriesP[i]);
        }
    }

    return(NULL);
}

// Open a folder in a library's list, or close it if it is open.
static void
toggleFolder(LibView *viewP, const char *pathP)
{
int i;

    for( i = 0; i < viewP->openCount; i++ )
    {
        if( !strcmp(viewP->openP[i], pathP) )
        {
            free(viewP->openP[i]);
            viewP->openP[i] = viewP->openP[--viewP->openCount];
            refreshLibrary(viewP);
            return;
        }
    }

    if( viewP->openCount == LIB_OPEN_MAX )
    {
        appError("%d folders are open already; close one first", LIB_OPEN_MAX);
        return;
    }

    if( (viewP->openP[viewP->openCount] = strdup(pathP)) )
    {
        viewP->openCount++;
    }
    refreshLibrary(viewP);
}

// Add a file or folder from a dialog to a library's index.txt.
static void
libraryAdd(LibView *viewP, const char *pathP)
{
    if( !libAdd(&viewP->lib, pathP) )
    {
        appError("not added: %s", viewP->lib.errorText);
        return;
    }

    appLog("%s added to %s", pathP, viewP->lib.indexP);
    refreshLibrary(viewP);
}

// Take the chosen entry's line out of its library's index.txt. The file it names is left alone.
static void
libraryDelete(LibView *viewP)
{
const LibEntry *entryP;

    if( !(entryP = selectedEntry(viewP)) || (entryP->line < 0) )
    {
        return;
    }

    if( !libDelete(&viewP->lib, entryP->line, entryP->pathP) )
    {
        appError("not deleted: %s", viewP->lib.errorText);
        return;
    }

    appLog("line %d, for %s, taken out of %s; the file is not touched", (entryP->line + 1), entryP->pathP,
        viewP->lib.indexP);
    viewP->selPath[0] = '\0';
    refreshLibrary(viewP);
}

// Run drumlist on the Drums tab's chosen image, for what it holds, when the choice or the
// image's modification time has changed since the last run.
static void
refreshDrumHolds(void)
{
const LibEntry *entryP;
struct stat st;
char *argv[4];
int status;
size_t len;

    entryP = selectedEntry(&drumView);
    if( !entryP || (entryP->kind != LIB_IMAGE) || stat(entryP->pathP, &st) )
    {
        drumHoldsPath[0] = '\0';
        drumHolds[0] = '\0';
        return;
    }

    if( !strcmp(drumHoldsPath, entryP->pathP) && (st.st_mtim.tv_sec == drumHoldsMtime.tv_sec) &&
        (st.st_mtim.tv_nsec == drumHoldsMtime.tv_nsec) )
    {
        return;
    }

    snprintf(drumHoldsPath, sizeof(drumHoldsPath), "%s", entryP->pathP);
    drumHoldsMtime = st.st_mtim;
    if( access(drumlistPath, X_OK) )
    {
        snprintf(drumHolds, sizeof(drumHolds), "%.4000s is not installed", drumlistPath);
        return;
    }

    argv[0] = drumlistPath;
    argv[1] = "-i";
    argv[2] = drumHoldsPath;
    argv[3] = NULL;
    status = runCapture(argv, drumHolds, sizeof(drumHolds), DRUMLIST_MS);
    if( status != 0 )
    {
        len = strlen(drumHolds);
        snprintf((drumHolds + len), (sizeof(drumHolds) - len), "%s", ((status < 0) ?
            "drumlist did not finish\n":"drumlist could not list it\n"));
    }
}

// Whether pidp1.config can take the drumfile line: it is written through the Settings tab's
// writer, so not over unsaved edits there, and the file is read again if it changed on disk.
// Returns false, with the reason shown, if it cannot.
static bool
drumConfigReady(void)
{
    if( countChanges().total > 0 )
    {
        appError("drum not picked: the Settings tab has unsaved changes; save or revert them first");
        return(false);
    }

    if( diskConflict || confChangedOnDisk(diskCfP) )
    {
        loadConfig();       // no unsaved edits, so nothing is dropped
    }

    return(true);
}

// The image pidp1.config's drumfile names, into bufP (CONF_MAX_VALUE + 1 bytes).
// Returns NULL when pdp23drum is the drum itself: no drumfile line, an empty one, or one that
// names pdp23drum, which the drum plugin takes as no drumfile.
static const char *
currentDrumFile(char *bufP)
{
struct stat fileSt, drumSt;

    if( !getValue(diskCfP, "drumfile", bufP) || !bufP[0] || !strcmp(bufP, drumPath) )
    {
        return(NULL);
    }

    if( !stat(bufP, &fileSt) && !stat(drumPath, &drumSt) && (fileSt.st_dev == drumSt.st_dev) &&
        (fileSt.st_ino == drumSt.st_ino) )
    {
        return(NULL);
    }

    return(bufP);
}

// Put drumPickPath on the drum: pidp1.config's drumfile is set to it, and the drum plugin copies
// it over pdp23drum, after copying the drum back to the image drumfile named before. With pidp1
// running, a reload makes the plugin take the new name now, or at the next dcl if a transfer
// is under way; with pidp1 stopped, it is copied in at the next start.
static void
putDrum(void)
{
    if( !drumConfigReady() )
    {
        return;
    }

    if( !confSet(editCfP, "drumfile", drumPickPath) || !confSave(editCfP) )
    {
        appError("drum not picked: %s", editCfP->errorText);
        confFree(editCfP);
        editCfP = confCopy(diskCfP);
        refreshOtherNames();
        return;
    }

    confFree(diskCfP);
    diskCfP = confCopy(editCfP);
    diskConflict = false;
    appLog("saved %s: drumfile=%s", configPath, drumPickPath);
    if( pdp1Count > 0 )
    {
        appLog("reloading: the drum plugin copies it onto pdp23drum");
        queueScript("reload");
    }
    else
    {
        appLog("pidp1 copies it onto pdp23drum when it next starts");
    }
}

// Pick: set drumfile to the image. When drumfile already names an image, the drum plugin copies
// the drum back to it first, so the pick is made at once. When pdp23drum is the drum itself,
// nothing would be copied back: keep the drum in pdp23drum.bak (owner, D1), then ask whether to
// save it to the library first. With no drum file yet there is nothing to keep.
static void
pickDrum(const char *pathP)
{
char error[512];
char current[CONF_MAX_VALUE + 1];
const char *currentP;

    // configuration.c reads a value with %63s, so a longer name or a space would be cut short.
    if( (strlen(pathP) > CONF_MAX_VALUE) || strpbrk(pathP, " \t") )
    {
        appError("drum not picked: pidp1.config's drumfile takes a path of up to %d characters with no "
            "space; move or rename %s", CONF_MAX_VALUE, pathP);
        return;
    }

    if( !drumConfigReady() )
    {
        return;
    }

    snprintf(drumPickPath, sizeof(drumPickPath), "%s", pathP);
    currentP = currentDrumFile(current);
    if( currentP && !strcmp(currentP, pathP) )
    {
        appLog("drumfile already names %s; nothing to pick", pathP);
        return;
    }

    if( currentP || access(drumPath, F_OK) )
    {
        if( currentP )
        {
            appLog("the drum goes back to %s before %s is copied in", currentP, pathP);
        }
        putDrum();
        return;
    }

    if( !fileCopy(drumPath, drumBakPath, error, sizeof(error)) )
    {
        appError("drum not picked: keeping it in %s: %s", drumBakPath, error);
        return;
    }

    appLog("the drum as it was is in %s", drumBakPath);
    drumAsking = true;
}

// Save the drum to pathP, from the drum dialog. A name with no extension gets .drm, and a file
// outside Drums/ gets an index.txt line so it is listed. pickAfter is true when Pick's question
// opened the dialog: the pick is made once the drum is saved.
static void
saveDrum(const char *pathP, bool pickAfter)
{
char target[PATH_MAX];
char full[PATH_MAX];
char error[512];
const char *baseP;
size_t dirLen;

    if( pathP[0] != '/' )
    {
        appError("drum not saved: \"%s\" is not an absolute path", pathP);
        return;
    }

    baseP = baseName(pathP);
    if( (strchr(baseP, '.') == NULL) || (baseP[0] == '.') )
    {
        if( snprintf(target, sizeof(target), "%s.drm", pathP) >= (int)sizeof(target) )
        {
            appError("drum not saved: \"%s\" is too long", pathP);
            return;
        }

        // The dialog asked about replacing the name chosen, not this one.
        if( !access(target, F_OK) )
        {
            appError("drum not saved: %s exists; choose it by that name to replace it", target);
            return;
        }
    }
    else
    {
        snprintf(target, sizeof(target), "%s", pathP);
    }

    pathCollapse(target, full);
    if( !strcmp(full, drumPath) || !strcmp(full, drumBakPath) )
    {
        appError("drum not saved: choose a file other than %s", full);
        return;
    }

    if( !fileCopy(drumPath, full, error, sizeof(error)) )
    {
        appError("drum not saved: %s", error);
        return;
    }
    appLog("the drum is saved to %s", full);
    if( pdp1Count > 0 )
    {
        appLog("pidp1 is running: a program writing the drum just then can leave a mix in the saved file");
    }

    dirLen = strlen(drumsDir);
    if( (strncmp(full, drumsDir, dirLen) != 0) || (full[dirLen] != '/') )
    {
        if( libAdd(&drumView.lib, full) )
        {
            appLog("%s added to %s", full, drumView.lib.indexP);
        }
        else if( strstr(drumView.lib.errorText, "already line") )
        {
            appLog("%s", drumView.lib.errorText);
        }
        else
        {
            appError("saved, but not listed: %s", drumView.lib.errorText);
        }
    }
    refreshLibrary(&drumView);

    if( pickAfter )
    {
        putDrum();
    }
}

// The disk's modules as pidp1.config on disk sets them for the plugin, the last line of each
// name winning. Returns the count, with the files' pattern in patternP (PATH_MAX bytes).
static int
diskModuleCount(char *patternP)
{
char modules[CONF_MAX_VALUE + 1];
char file[CONF_MAX_VALUE + 1];

    return( diskModules(getValue(diskCfP, "ibm1301modules", modules), getValue(diskCfP, "ibm1301file", file),
        moduleDefault, patternP) );
}

// A module's file, and its .bak, into outP and bakP (PATH_MAX bytes each; bakP may be NULL).
// Returns false, with the reason shown, if the module is not installed or the path is too long.
static bool
moduleFile(int module, char *outP, char *bakP)
{
char pattern[PATH_MAX];
int count;

    count = diskModuleCount(pattern);
    if( (module < 0) || (module >= count) )
    {
        appError("module %d is not installed: ibm1301modules is %d", module, count);
        return(false);
    }

    if( !diskModulePath(pattern, module, outP) ||
        (bakP && (snprintf(bakP, PATH_MAX, "%s.bak", outP) >= PATH_MAX)) )
    {
        appError("module %d's file name, from %s, is too long", module, pattern);
        return(false);
    }

    return(true);
}

// Whether the files aP and bP are one file, by device and inode.
static bool
sameFile(const char *aP, const char *bP)
{
struct stat aSt, bSt;

    return( !stat(aP, &aSt) && !stat(bP, &bSt) && (aSt.st_dev == bSt.st_dev) && (aSt.st_ino == bSt.st_ino) );
}

// Whether a library's image is in use, so that deleting it would leave a plugin on a file no
// longer there: the drum's drumfile, a disk module's file, a mounted microtape.
// Returns true, with what uses it in whyP (whyLen bytes), if it is.
static bool
imageInUse(const LibView *viewP, const char *pathP, char *whyP, size_t whyLen)
{
char current[CONF_MAX_VALUE + 1];
char pattern[PATH_MAX];
char file[PATH_MAX];
int count, m, d;

    if( viewP == &drumView )
    {
        if( currentDrumFile(current) && sameFile(current, pathP) )
        {
            snprintf(whyP, whyLen, "drumfile names it, the image the drum is copied back to; pick another first");
            return(true);
        }
    }
    else if( viewP == &diskView )
    {
        count = diskModuleCount(pattern);
        for( m = 0; m < count; m++ )
        {
            if( diskModulePath(pattern, m, file) && sameFile(file, pathP) )
            {
                snprintf(whyP, whyLen, "it is module %d's file", m);
                return(true);
            }
        }
    }
    else if( viewP == &tapeView )
    {
        refreshMicrotapes();
        if( (d = tapeElsewhere(0, pathP)) )
        {
            snprintf(whyP, whyLen, "it is on drive %d; unmount it first", d);
            return(true);
        }
    }

    return(false);
}

// Delete entry: the chosen entry's index.txt line is taken out, its file left alone; an image in
// the library folder or a subfolder of it, named by no line, is deleted once the question that
// names it is answered (owner, S3).
static void
libraryDeleteChosen(LibView *viewP)
{
const LibEntry *entryP;

    if( !(entryP = selectedEntry(viewP)) )
    {
        return;
    }

    if( entryP->line >= 0 )
    {
        libraryDelete(viewP);
    }
    else if( (entryP->kind == LIB_IMAGE) && libInFolder(&viewP->lib, entryP->pathP) )
    {
        snprintf(viewP->deletePath, sizeof(viewP->deletePath), "%s", entryP->pathP);
        viewP->deleteAsking = true;
    }
}

// Delete the file Delete entry's question named, unless something uses it.
static void
libraryDeleteFile(LibView *viewP)
{
char why[256];

    if( imageInUse(viewP, viewP->deletePath, why, sizeof(why)) )
    {
        appError("%s not deleted: %s", viewP->deletePath, why);
        return;
    }

    if( !libDeleteFile(&viewP->lib, viewP->deletePath) )
    {
        appError("not deleted: %s", viewP->lib.errorText);
        return;
    }

    appLog("%s deleted", viewP->deletePath);
    viewP->selPath[0] = '\0';
    refreshLibrary(viewP);
    if( viewP == &drumView )
    {
        refreshDrumHolds();
    }
}

// The cylinder typed on the Disks tab, or -1 if it is not one: digits, 0 to DISK_CYLINDERS - 1.
static int
dumpCylinder(void)
{
int cyl, i;

    cyl = 0;
    for( i = 0; dumpCyl[i]; i++ )
    {
        if( (dumpCyl[i] < '0') || (dumpCyl[i] > '9') || (i > 2) )
        {
            return(-1);
        }
        cyl = ((cyl * 10) + (dumpCyl[i] - '0'));
    }

    return( ((i > 0) && (cyl < DISK_CYLINDERS))?cyl:-1 );
}

// Dump cylinder cyl of the disk image fileP, or the track typed with it, with dsk1301 dump, and
// open the panel with its output or why there is none. whatP names the file in its heading. The
// track is passed as typed, so dsk1301 says why one is not in the cylinder.
static void
runDump(const char *fileP, const char *whatP, int cyl)
{
char cylText[16];
char *argv[6];
int status;
size_t len;

    snprintf(cylText, sizeof(cylText), "%d", cyl);
    snprintf(dumpTitle, sizeof(dumpTitle), "dsk1301 dump of %.4000s, cylinder %d%s%s", whatP, cyl,
        (dumpTrack[0]?", track ":""), dumpTrack);
    dumpOpen = true;
    dumpScrollTop = true;
    if( access(dsk1301Path, X_OK) )
    {
        snprintf(dumpText, sizeof(dumpText), "%.4000s is not installed", dsk1301Path);
        return;
    }

    argv[0] = dsk1301Path;
    argv[1] = "dump";
    argv[2] = (char *)fileP;
    argv[3] = cylText;
    argv[4] = (dumpTrack[0]?dumpTrack:NULL);
    argv[5] = NULL;
    status = runCapture(argv, dumpText, sizeof(dumpText), DSK1301_MS);
    if( status != 0 )
    {
        len = strlen(dumpText);
        snprintf((dumpText + len), (sizeof(dumpText) - len), "%s", ((status < 0) ?
            "dsk1301 did not finish\n":"dsk1301 could not dump it\n"));
    }
}

// Copy diskPickPath onto module diskPickModule, with the module's number in its header (owner,
// K8). With pidp1 running and the module's file there, it is written over in place, so the disk
// plugin, which keeps the file mapped and reopens it only when its settings change, sees the new
// image at once (owner, K1); otherwise through a temporary file and a rename.
static void
putModule(void)
{
char file[PATH_MAX];
char error[1024];
struct stat st;
bool inPlace;

    if( !moduleFile(diskPickModule, file, NULL) )
    {
        return;
    }

    inPlace = ((pdp1Count > 0) && !stat(file, &st) && (st.st_size == DISK_IMAGE_SIZE));
    if( !diskCopyIn(diskPickPath, file, diskPickModule, inPlace, error, sizeof(error)) )
    {
        appError("disk not picked: %s", error);
        return;
    }

    appLog("module %d: %s copied onto %s", diskPickModule, diskPickPath, file);
    if( inPlace )
    {
        appLog("written in place: the running disk plugin sees it at once; a transfer under way "
            "just then can see a mix");
    }
}

// Pick: copy the image onto the chosen module. When the module has a file, it is first kept in
// its .bak, and the tab asks whether to save it to the library (owner, K2, as the drum's D1).
static void
pickModule(const char *pathP)
{
char file[PATH_MAX];
char bak[PATH_MAX];
char error[1024];
struct stat imageSt, fileSt;

    if( !diskImageCheck(pathP, error, sizeof(error)) )
    {
        appError("disk not picked: %s", error);
        return;
    }
    if( !moduleFile(moduleChosen, file, bak) )
    {
        return;
    }

    if( !stat(pathP, &imageSt) && !stat(file, &fileSt) && (imageSt.st_dev == fileSt.st_dev) &&
        (imageSt.st_ino == fileSt.st_ino) )
    {
        appLog("%s is module %d's own file; nothing to pick", pathP, moduleChosen);
        return;
    }

    snprintf(diskPickPath, sizeof(diskPickPath), "%s", pathP);
    diskPickModule = moduleChosen;
    if( access(file, F_OK) )
    {
        putModule();
        return;
    }

    if( !diskCopyIn(file, bak, moduleChosen, false, error, sizeof(error)) )
    {
        appError("disk not picked: keeping module %d in %s: %s", moduleChosen, bak, error);
        return;
    }

    appLog("module %d as it was is in %s", moduleChosen, bak);
    diskAsking = true;
}

// Save module diskSaveModule to pathP, from the disk dialog. A name with no extension gets .dsk,
// and a file outside Disk/ gets an index.txt line so it is listed. pickAfter is true when Pick's
// question opened the dialog: the pick is made once the module is saved.
static void
saveModule(const char *pathP, bool pickAfter)
{
char target[PATH_MAX];
char full[PATH_MAX];
char file[PATH_MAX];
char bak[PATH_MAX];
char error[1024];
const char *baseP;
size_t dirLen;

    if( pathP[0] != '/' )
    {
        appError("module not saved: \"%s\" is not an absolute path", pathP);
        return;
    }
    if( !moduleFile(diskSaveModule, file, bak) )
    {
        return;
    }

    baseP = baseName(pathP);
    if( (strchr(baseP, '.') == NULL) || (baseP[0] == '.') )
    {
        if( snprintf(target, sizeof(target), "%s.dsk", pathP) >= (int)sizeof(target) )
        {
            appError("module not saved: \"%s\" is too long", pathP);
            return;
        }

        // The dialog asked about replacing the name chosen, not this one.
        if( !access(target, F_OK) )
        {
            appError("module not saved: %s exists; choose it by that name to replace it", target);
            return;
        }
    }
    else
    {
        snprintf(target, sizeof(target), "%s", pathP);
    }

    pathCollapse(target, full);
    if( !strcmp(full, file) || !strcmp(full, bak) )
    {
        appError("module not saved: choose a file other than %s", full);
        return;
    }

    // A module the plugin would not open is no image to keep.
    if( !diskImageCheck(file, error, sizeof(error)) ||
        !diskCopyIn(file, full, diskSaveModule, false, error, sizeof(error)) )
    {
        appError("module not saved: %s", error);
        return;
    }
    appLog("module %d is saved to %s", diskSaveModule, full);
    if( pdp1Count > 0 )
    {
        appLog("pidp1 is running: a program writing the disk just then can leave a mix in the saved file");
    }

    dirLen = strlen(diskLibDir);
    if( (strncmp(full, diskLibDir, dirLen) != 0) || (full[dirLen] != '/') )
    {
        if( libAdd(&diskView.lib, full) )
        {
            appLog("%s added to %s", full, diskView.lib.indexP);
        }
        else if( strstr(diskView.lib.errorText, "already line") )
        {
            appLog("%s", diskView.lib.errorText);
        }
        else
        {
            appError("saved, but not listed: %s", diskView.lib.errorText);
        }
    }
    refreshLibrary(&diskView);

    if( pickAfter )
    {
        putModule();
    }
}

// The name mtp is given for a library image: relative to Microtapes/ when it is in there, as mtp
// and the plugin take a relative name, else its full path, into outP (PATH_MAX bytes).
static void
tapeMtpName(const char *pathP, char *outP)
{
size_t dirLen;

    dirLen = strlen(microtapeDir);
    if( !strncmp(pathP, microtapeDir, dirLen) && (pathP[dirLen] == '/') && pathP[dirLen + 1] )
    {
        snprintf(outP, PATH_MAX, "%s", (pathP + dirLen + 1));
    }
    else
    {
        snprintf(outP, PATH_MAX, "%s", pathP);
    }
}

// The audio state a reply to an audio command gives: "Audio on, cutoff1 ..." to a query, and
// "Audio is on, use query ..." to on and off.
// Returns 1 on, 0 off, -1 a reply that gives neither.
static int
audioFromReply(const char *replyP)
{
    if( strncmp(replyP, "Audio ", 6) )
    {
        return(-1);
    }

    replyP += 6;
    if( !strncmp(replyP, "is ", 3) )
    {
        replyP += 3;
    }

    if( !strncmp(replyP, "off", 3) )
    {
        return(0);
    }

    return( !strncmp(replyP, "on", 2)?1:-1 );
}

// Send audio on or off to the emulator, and keep the state its reply gives.
// Only a click, or the put-back after a reload of a state a click set, sends one: the emulator
// applies its audio flag after every audio command, so even a query starts the sound when the
// flag is on, and the owner wants the sound started only by a click (01-Oct-2026).
// Returns false if no reply gave the state.
static bool
audioCommand(const char *wordP)
{
char line[32];
char reply[512];
int result;

    snprintf(line, sizeof(line), "audio %s", wordP);
    result = portCommand(EMU_PORT, line, reply, sizeof(reply));
    audioState = ((result == 0)?audioFromReply(reply):-1);
    if( result != 0 )
    {
        appError("\"%s\" not sent: %s", line, ((result == -1)?"the emulator is not running" :
            ((result == -2)?"no answer":"port error")));
    }
    else if( audioState < 0 )
    {
        appError("\"%s\": the reply gives no audio state: %s", line, reply);
    }
    else
    {
        appLog("sent \"%s\" to the emulator on %d: %s", line, EMU_PORT, reply);
    }

    return(audioState >= 0);
}

// Format a float so the parser keeps it as one: always with a '.', trailing zeros trimmed.
static void
formatFloat(double value, char *outP, size_t outLen)
{
char *endP;

    snprintf(outP, outLen, "%.4f", value);
    endP = (outP + strlen(outP) - 1);
    while( (*endP == '0') && (*(endP - 1) != '.') )
    {
        *endP-- = '\0';
    }
}

// Send one Live tab command to the emulator, log it, and put the reply, or why there is none,
// into noteP (noteLen bytes).
// Returns true if the emulator replied.
static bool
liveCommand(const char *lineP, char *noteP, size_t noteLen, char *replyP, size_t replyLen)
{
int result;

    result = portCommand(EMU_PORT, lineP, replyP, replyLen);
    if( result != 0 )
    {
        appError("\"%s\" not sent: %s", lineP, ((result == -1)?"the emulator is not running" :
            ((result == -2)?"no answer":"port error")));
        snprintf(noteP, noteLen, "not sent");
        return(false);
    }

    appLog("sent \"%s\" to the emulator on %d: %s", lineP, EMU_PORT, replyP);
    snprintf(noteP, noteLen, "%s", (replyP[0]?replyP:"sent, no reply"));
    return(true);
}

// A number as the emulator printed it with %f, trailing zeros trimmed to one after the point.
static void
liveNumber(double value, char *outP, size_t outLen)
{
char *endP;

    snprintf(outP, outLen, "%f", value);
    endP = (outP + strlen(outP) - 1);
    while( (endP > outP) && (*endP == '0') && (*(endP - 1) != '.') )
    {
        *endP-- = '\0';
    }
}

// Fill the four channel rows from "... now a, b, c, d Hz", the reply to an all-channels cutoff.
static void
liveTakeChannels(const char *replyP, const char *noteP)
{
double cutoffs[4];
const char *nowP;
int i;

    if( !(nowP = strstr(replyP, " now ")) ||
        (sscanf(nowP, " now %lf, %lf, %lf, %lf Hz", &cutoffs[0], &cutoffs[1], &cutoffs[2], &cutoffs[3]) != 4) )
    {
        return;
    }

    for( i = 0; i < 4; i++ )
    {
        liveNumber(cutoffs[i], liveText[LIVE_CUTOFF + 1 + i], sizeof(liveText[0]));
        snprintf(liveNote[LIVE_CUTOFF + 1 + i], sizeof(liveNote[0]), "%s", noteP);
        liveFileRow[LIVE_CUTOFF + 1 + i] = false;
    }
}

// Send a Live tab row's value. It is checked against the schema's range first, and an
// out-of-range value is reported and not sent.
static void
liveSetValue(int i)
{
const SchemaEntry *entryP;
char line[96];
char reply[512];
char *endP;
double value;
int c;

    entryP = schemaFind(schemaP, liveValues[i].nameP);
    if( entryP && (entryP->type == SCHEMA_INT) )
    {
        value = (double)strtol(liveText[i], &endP, 10);
    }
    else
    {
        value = strtod(liveText[i], &endP);
    }

    if( !liveText[i][0] || *endP || !isfinite(value) )
    {
        appError("%s: \"%s\" is not a %s; not sent", liveValues[i].nameP, liveText[i],
            ((entryP && (entryP->type == SCHEMA_INT))?"whole number":"number"));
        snprintf(liveNote[i], sizeof(liveNote[i]), "not a number; not sent");
        return;
    }

    if( entryP && entryP->hasRange && ((value < entryP->rangeLow) || (value > entryP->rangeHigh)) )
    {
        appError("%s: %s is out of range, %g to %g; not sent", liveValues[i].nameP, liveText[i],
            entryP->rangeLow, entryP->rangeHigh);
        snprintf(liveNote[i], sizeof(liveNote[i]), "out of range, %g to %g; not sent", entryP->rangeLow,
            entryP->rangeHigh);
        return;
    }

    snprintf(line, sizeof(line), "audio %s %.*s", liveValues[i].wordP, CONF_MAX_VALUE, liveText[i]);
    liveFileRow[i] = false;
    if( !liveCommand(line, liveNote[i], sizeof(liveNote[i]), reply, sizeof(reply)) )
    {
        return;
    }

    snprintf(liveSent[i], sizeof(liveSent[i]), "%.*s", CONF_MAX_VALUE, liveText[i]);
    if( i == LIVE_CUTOFF )
    {
        // It replaces the four channels' cutoffs, and the CHM filters, in the emulator.
        for( c = (LIVE_CUTOFF + 1); c <= (LIVE_CUTOFF + 4); c++ )
        {
            liveSent[c][0] = '\0';
        }
        liveChm = false;
        liveTakeChannels(reply, "from the all-channels cutoff");
    }
}

// Read current values: send audio query and fill the fields and the on/off state from the reply,
// "Audio on, cutoff1 x Hz, cutoff2 x Hz, cutoff3 x Hz, cutoff4 x Hz, gain V, tuning V sample rate N".
static void
liveReadValues(void)
{
char reply[512];
char note[160];
char state[8];
double cutoffs[4], gain, tuning;
int rate, i;

    if( !liveCommand("audio query", note, sizeof(note), reply, sizeof(reply)) )
    {
        return;
    }

    if( sscanf(reply, "Audio %7[a-z], cutoff1 %lf Hz, cutoff2 %lf Hz, cutoff3 %lf Hz, cutoff4 %lf Hz, gain %lf, "
        "tuning %lf sample rate %d", state, &cutoffs[0], &cutoffs[1], &cutoffs[2], &cutoffs[3], &gain, &tuning,
        &rate) != 8 )
    {
        appError("the reply to \"audio query\" was not understood: %s", reply);
        return;
    }

    audioState = audioFromReply(reply);
    liveRead = true;
    for( i = 0; i < 4; i++ )
    {
        liveNumber(cutoffs[i], liveText[LIVE_CUTOFF + 1 + i], sizeof(liveText[0]));
    }
    liveNumber(gain, liveText[LIVE_GAIN], sizeof(liveText[0]));
    liveNumber(tuning, liveText[LIVE_TUNING], sizeof(liveText[0]));
    snprintf(liveText[LIVE_RATE], sizeof(liveText[0]), "%d", rate);
    for( i = 0; i < LIVE_COUNT; i++ )
    {
        liveFileRow[i] = false;
        snprintf(liveNote[i], sizeof(liveNote[i]), "%s", ((i == LIVE_CUTOFF) ?
            "not reported; the channels are below":"from the emulator"));
    }
    liveText[LIVE_CUTOFF][0] = '\0';
}

// CHM filters: audio cutoff 0 puts back the music interface's own filters on all four channels.
static void
liveChmFilters(void)
{
char reply[512];
int c;

    if( !liveCommand("audio cutoff 0", liveNote[LIVE_CUTOFF], sizeof(liveNote[0]), reply, sizeof(reply)) )
    {
        return;
    }

    for( c = LIVE_CUTOFF; c <= (LIVE_CUTOFF + 4); c++ )
    {
        liveSent[c][0] = '\0';
    }
    liveChm = true;
    liveText[LIVE_CUTOFF][0] = '\0';
    liveFileRow[LIVE_CUTOFF] = false;
    liveTakeChannels(reply, "the CHM filter's");
}

// Send the values set here again, after a reload put the file's back: the CHM filters first,
// then the all-channels cutoff, then the channels, which override it, as they were set.
static void
liveSendAgain(void)
{
char line[96];
char reply[512];
int i;

    appLog("putting the values set on the Live tab back after the reload");
    if( liveChm )
    {
        liveCommand("audio cutoff 0", liveNote[LIVE_CUTOFF], sizeof(liveNote[0]), reply, sizeof(reply));
    }

    for( i = 0; i < LIVE_COUNT; i++ )
    {
        if( liveSent[i][0] )
        {
            snprintf(line, sizeof(line), "audio %s %.*s", liveValues[i].wordP, CONF_MAX_VALUE, liveSent[i]);
            liveCommand(line, liveNote[i], sizeof(liveNote[i]), reply, sizeof(reply));
        }
    }
}

// Save to pidp1.config: write the values set here, through the Settings tab's writer, with no
// reload, since the emulator already has them. An all-channels cutoff comments out the
// channel lines that were not Set after it, since a channel line overrides it; the CHM filters
// comment out all five, no line being the filter's own.
static void
liveSave(void)
{
char value[CONF_MAX_VALUE + 1];
char names[256];
const SchemaEntry *entryP;
size_t len;
bool ok;
int i, c;

    if( countChanges().total > 0 )
    {
        appError("not saved: the Settings tab has unsaved changes; save or revert them first");
        return;
    }

    if( diskConflict || confChangedOnDisk(diskCfP) )
    {
        loadConfig();       // no unsaved edits, so nothing is dropped
    }

    ok = true;
    names[0] = '\0';
    len = 0;
    if( liveChm )
    {
        for( c = LIVE_CUTOFF; ok && (c <= (LIVE_CUTOFF + 4)); c++ )
        {
            ok = confUnset(editCfP, liveValues[c].nameP);
        }
        len += snprintf(names + len, (sizeof(names) - len), "the CHM filters");
    }

    for( i = 0; ok && (i < LIVE_COUNT); i++ )
    {
        if( !liveSent[i][0] )
        {
            continue;
        }

        entryP = schemaFind(schemaP, liveValues[i].nameP);
        if( entryP && (entryP->type == SCHEMA_FLOAT) )
        {
            formatFloat(atof(liveSent[i]), value, sizeof(value));     // the reader takes a float with its point
        }
        else
        {
            snprintf(value, sizeof(value), "%.*s", CONF_MAX_VALUE, liveSent[i]);
        }

        ok = confSet(editCfP, liveValues[i].nameP, value);
        for( c = (LIVE_CUTOFF + 1); ok && (i == LIVE_CUTOFF) && (c <= (LIVE_CUTOFF + 4)); c++ )
        {
            if( !liveSent[c][0] )
            {
                ok = confUnset(editCfP, liveValues[c].nameP);
            }
        }

        if( len < (sizeof(names) - 1) )
        {
            len += snprintf(names + len, (sizeof(names) - len), "%s%s=%s", (len?", ":""), liveValues[i].nameP, value);
        }
    }

    if( !ok || !confSave(editCfP) )
    {
        appError("not saved: %s", editCfP->errorText);
        confFree(editCfP);
        editCfP = confCopy(diskCfP);
        refreshOtherNames();
        return;
    }

    appLog("saved %s: %s; no reload, the emulator has them", configPath, names);
    confFree(diskCfP);
    diskCfP = confCopy(editCfP);
    diskConflict = false;
}

// The multiply and divide state a reply gives, "mul-div now on" or "off".
// Returns 1 on, 0 off, -1 a reply that gives neither.
static int
muldivFromReply(const char *replyP)
{
    if( !strcmp(replyP, "mul-div now on") )
    {
        return(1);
    }

    return( !strcmp(replyP, "mul-div now off")?0:-1 );
}

// Read multiply and divide every MULDIV_POLL_MS while the Live tab shows it. muldiv with a word
// that is not on or off changes nothing and replies the state, so this is a pure read and a
// change made elsewhere shows. Only a change is logged.
// Called on every pass of the event loop.
static void
pollMuldiv(void)
{
char reply[128];
int state;

    if( (pdp1Count == 0) || !portUp )
    {
        muldivState = -1;
        muldivMs = 0;
        return;
    }

    if( (tab != TAB_LIVE) || ((muldivMs != 0) && ((SDL_GetTicks() - muldivMs) < MULDIV_POLL_MS)) )
    {
        return;
    }

    muldivMs = (SDL_GetTicks() | 1);    // never 0, which means read at once
    state = ((portCommand(EMU_PORT, "muldiv ?", reply, sizeof(reply)) == 0)?muldivFromReply(reply):-1);
    if( (state >= 0) && (state != muldivState) )
    {
        appLog("multiply and divide is %s", (state?"on":"off"));
    }
    muldivState = state;
}

// Turn multiply and divide on or off, until the next reload.
static void
muldivSet(bool on)
{
char reply[128];
char note[160];

    if( liveCommand((on?"muldiv on":"muldiv off"), note, sizeof(note), reply, sizeof(reply)) )
    {
        muldivState = muldivFromReply(reply);
    }
}

// The machine's state in a reply to run ?. An emulator older than the command replies ok to it.
// Returns RUN_UNKNOWN for any other reply.
static RunState
runFromReply(const char *replyP)
{
    if( !strcmp(replyP, "running") )
    {
        return(RUN_RUNNING);
    }

    if( !strcmp(replyP, "halted") )
    {
        return(RUN_HALTED);
    }

    if( !strcmp(replyP, "power off") )
    {
        return(RUN_POWER_OFF);
    }

    return(RUN_UNKNOWN);
}

// Read the machine's state every RUN_POLL_MS while the emulator answers, for the strip's Run,
// Continue and Halt. A program, a panel or ad1 can change it, so it is read, never assumed from
// a click. Only a change is logged.
// Called on every pass of the event loop.
static void
pollRun(void)
{
char reply[64];
RunState state;

    if( (pdp1Count == 0) || !portUp )
    {
        runState = RUN_UNKNOWN;
        runMs = 0;
        return;
    }

    if( (runMs != 0) && ((SDL_GetTicks() - runMs) < RUN_POLL_MS) )
    {
        return;
    }

    runMs = (SDL_GetTicks() | 1);       // never 0, which means read at once
    state = ((portCommand(EMU_PORT, "run ?", reply, sizeof(reply)) == 0)?runFromReply(reply):RUN_UNKNOWN);
    if( (state != RUN_UNKNOWN) && (state != runState) )
    {
        appLog("the machine is %s", reply);
    }
    runState = state;
}

// Press a panel key through the emulator: wordP is run, cont or halt. The state is read again
// RUN_AFTER_MS later, by when the emulator's main loop has taken the key.
static void
runKey(const char *wordP)
{
char reply[128];
int result;

    result = portCommand(EMU_PORT, wordP, reply, sizeof(reply));
    if( result != 0 )
    {
        appError("\"%s\" not sent: %s", wordP, ((result == -1)?"the emulator is not running" :
            ((result == -2)?"no answer":"port error")));
    }
    else if( strcmp(reply, "ok") )
    {
        appError("\"%s\": %s", wordP, reply);
    }
    else
    {
        appLog("sent \"%s\" to the emulator on %d", wordP, EMU_PORT);
    }

    runMs = ((SDL_GetTicks() - RUN_POLL_MS + RUN_AFTER_MS) | 1);
}

// Put the audio back after a reload, and forget it when the emulator goes. It is never read,
// since a read can start the sound (audioCommand).
// Called on every pass of the event loop.
static void
pollAudio(void)
{
    if( (audioRestore >= 0) || liveRestore )
    {
        // No reads until the reload has ended and the emulator has had time to take its SIGHUP;
        // a read before then would keep the state the reload is about to replace.
        if( (audioRestoreMs != 0) && ((SDL_GetTicks() - audioRestoreMs) >= AUDIO_RESTORE_MS) )
        {
            if( audioRestore >= 0 )
            {
                appLog("putting the audio back %s after the reload", (audioRestore?"on":"off"));
                audioCommand(audioRestore?"on":"off");
            }
            if( liveRestore )
            {
                liveSendAgain();
            }
            audioRestore = -1;
            liveRestore = false;
        }
        return;
    }

    if( (pdp1Count == 0) || !portUp )
    {
        audioState = -1;
    }

    // An emulator that has gone takes what was set here with it; the next has the file's values.
    if( (pdp1Count == 0) && (liveAnySet() || liveRead) )
    {
        liveForget();
    }
}

// Take the child's output: log whole lines, and keep a dialog's last line as its answer.
static void
takeChildOutput(const char *textP)
{
size_t i;

    for( i = 0; textP[i]; i++ )
    {
        if( (textP[i] != '\n') && (childPartialLen < (sizeof(childPartial) - 1)) )
        {
            childPartial[childPartialLen++] = textP[i];
            continue;
        }

        if( textP[i] != '\n' )
        {
            continue;               // an overlong line is cut
        }

        childPartial[childPartialLen] = '\0';
        if( isDialog(job) )
        {
            // Tk can warn, and the helper says why it failed, on the same pipe; the chosen file
            // is the line that is a path.
            if( childPartial[0] == '/' )
            {
                snprintf(dialogPath, sizeof(dialogPath), "%s", childPartial);
            }
            else if( childPartialLen > 0 )
            {
                appLog("dialog: %s", childPartial);
            }
        }
        else if( childPartialLen > 0 )
        {
            appLog("  %s", childPartial);
            if( job == JOB_COMMAND )
            {
                // The last line says why a program failed; fastload and ovlload say when they
                // will not start a tape, and ovlload when it wrote over another tool's track.
                snprintf(commandLast, sizeof(commandLast), "%.*s", (int)(sizeof(commandLast) - 1), childPartial);
                if( strstr(childPartial, "stop directive") )
                {
                    commandSawStop = true;
                }
                if( (command == CMD_OVLLOAD) && strstr(childPartial, "overwritten by") )
                {
                    commandSawOverwrite = true;
                }
            }
        }

        childPartialLen = 0;
    }
}

// Poll the running child, and act on it when it ends.
static void
pollChild(void)
{
char out[4096];
int result;
Job ended;
char named[PATH_MAX];
bool pickAfter;

    if( job == JOB_NONE )
    {
        startQueued();
        return;
    }

    result = childPoll(out, sizeof(out));
    takeChildOutput(out);
    if( result == 1 )
    {
        return;
    }

    if( childPartialLen > 0 )
    {
        takeChildOutput("\n");
    }

    ended = job;
    job = JOB_NONE;
    statusMs = 0;               // refresh the status at once
    pickAfter = (((ended == JOB_ASK_DRUMSAVE) && drumPickAfterSave) ||
        ((ended == JOB_ASK_DISKSAVE) && diskPickAfterSave));
    if( ended == JOB_ASK_DRUMSAVE )
    {
        drumPickAfterSave = false;
        if( pickAfter && !dialogPath[0] )
        {
            appLog("the drum was not saved, so the pick is not made");
        }
    }
    if( ended == JOB_ASK_DISKSAVE )
    {
        diskPickAfterSave = false;
        if( pickAfter && !dialogPath[0] )
        {
            appLog("module %d was not saved, so the pick is not made", diskPickModule);
        }
    }

    if( ended == JOB_SCRIPT )
    {
        appLog("%s finished, status %d", jobLabel, childStatus());
        if( ((audioRestore >= 0) || liveRestore) && (audioRestoreMs == 0) )
        {
            audioRestoreMs = (SDL_GetTicks() | 1);     // never 0, which means still running
        }
    }
    else if( ended == JOB_COMMAND )
    {
        commandEnded(childStatus());
    }
    else if( !dialogPath[0] && (childStatus() != 0) )
    {
        // Cancel exits 0; no zenity and no Tk (python3-tk), or no display, exits 1.
        appError("the file dialog failed, status %d, see the Log tab; it needs zenity or python3-tk", childStatus());
    }
    else if( !dialogPath[0] )
    {
        appLog("%s: canceled", jobLabel);
    }
    else if( ended == JOB_ASK_MOUNT )
    {
        mountTape(dialogPath);
    }
    else if( ended == JOB_ASK_LOAD )
    {
        fastLoad(dialogPath);
    }
    else if( ended == JOB_ASK_MICROTAPE )
    {
        if( dialogPath[0] != '/' )
        {
            appError("drive %d: not mounted: \"%s\" is not an absolute path", mtAskDrive, dialogPath);
        }
        else
        {
            // A name typed with no extension gets .mtp (owner, R3); one with any extension is
            // taken as typed, so an older .img tape still mounts.
            snprintf(named, sizeof(named), "%s", dialogPath);
            if( !strchr(baseName(named), '.') && ((strlen(named) + 4) < sizeof(named)) )
            {
                strcat(named, ".mtp");
            }
            mountMicrotape(mtAskDrive, named, microtapeLock(mtAskDrive), true);
        }
    }
    else if( ended == JOB_ASK_PUNCH )
    {
        savePunch(dialogPath);
    }
    else if( ended == JOB_ASK_DRUMSAVE )
    {
        saveDrum(dialogPath, pickAfter);
    }
    else if( ended == JOB_ASK_DISKSAVE )
    {
        saveModule(dialogPath, pickAfter);
    }
    else if( (ended == JOB_ASK_LIBFILE) || (ended == JOB_ASK_LIBFOLDER) )
    {
        libraryAdd(askViewP, dialogPath);
    }

    startQueued();
}

// Refresh process and port status, and notice pidp1.config, pdp1control.config or
// pdp1central.config changing on disk. Called once a second.
static void
refreshStatus(struct nk_context *ctxP)
{
ConfFile *newP;
const char *panelP, *interfaceP;
char panelBuf[CONF_MAX_VALUE + 1];
char interfaceBuf[CONF_MAX_VALUE + 1];

    pdp1Count = procCount("pdp1");
    panelP = controlChoice("frontpanel", "virtual", panelBuf);
    panelCount = procCount(!strcmp(panelP, "pidp")?"panel_pidp1":"vpanel_pdp1");
    interfaceP = controlChoice("interface", "web", interfaceBuf);
    if( !strcmp(interfaceP, "gui") )
    {
        frontCount = procCount("pdp1_periphES");
    }
    else if( !strcmp(interfaceP, "apps") )
    {
        frontCount = procCount("t30dpy");
    }
    else
    {
        frontCount = procCount("pdpsrv");
    }
    t30Count = procCount("t30dpy");
    usbCount = procCount("pdp1_usb_monitor");
    portUp = portAnswers(EMU_PORT);
    refreshMicrotapes();

    // A library is read only while its tab is shown, so a change made elsewhere shows within a second.
    if( tab == TAB_MICROTAPE )
    {
        refreshLibrary(&tapeView);
    }
    else if( tab == TAB_DRUMS )
    {
        refreshLibrary(&drumView);
        refreshDrumHolds();
    }
    else if( tab == TAB_DISKS )
    {
        refreshLibrary(&diskView);
    }

    if( controlCfP && confChangedOnDisk(controlCfP) && (newP = confLoad(controlPath)) )
    {
        confFree(controlCfP);
        controlCfP = newP;
    }

    if( styleCfP && confChangedOnDisk(styleCfP) )
    {
        appLog("%s changed on disk; colors reloaded", stylePath);
        loadStyle(ctxP);
    }

    if( diskCfP && confChangedOnDisk(diskCfP) && !diskConflict )
    {
        if( countChanges().total == 0 )
        {
            appLog("%s changed on disk; reloaded", configPath);
            loadConfig();
        }
        else
        {
            diskConflict = true;
        }
    }
}

// Leave pdp1central, leaving the emulator and everything it started running. A running script
// writes to our pipe, and would die of SIGPIPE at its next line once we are gone, cutting a start
// or stop short; so the first request waits for the child and the queue, and a second one leaves
// at once.
static void
requestExit(void)
{
    if( ((job == JOB_NONE) && (queueCount == 0)) || exitPending )
    {
        exitNow = true;
        return;
    }

    exitPending = true;
    appLog("exit: waiting for %s to finish", ((job != JOB_NONE)?jobLabel:"the queued commands"));
}

// Draw a status indicator and its label beside it.
static void
indicator(struct nk_context *ctxP, const char *labelP, bool on)
{
struct nk_rect bounds;
struct nk_command_buffer *canvasP;
struct nk_rect dot;

    canvasP = nk_window_get_canvas(ctxP);
    bounds = nk_widget_bounds(ctxP);
    nk_labelf(ctxP, NK_TEXT_LEFT, "    %s", labelP);
    dot = nk_rect((bounds.x + 4), (bounds.y + ((bounds.h - 14) / 2)), 14, 14);
    nk_fill_circle(canvasP, dot, (on?styleColors[STYLE_INDICATOR_ON]:styleColors[STYLE_INDICATOR_OFF]));
}

// An indicator in a row begun with nk_layout_row_begin(NK_STATIC), as wide as its label and a gap.
static void
indicatorSized(struct nk_context *ctxP, const char *labelP, bool on)
{
const struct nk_user_font *fontP;

    fontP = ctxP->style.font;
    nk_layout_row_push(ctxP, (fontP->width(fontP->userdata, fontP->height, labelP, (int)strlen(labelP)) + 64));
    indicator(ctxP, labelP, on);
}

// A button that is drawn disabled when it cannot be used. Returns true when clicked.
static bool
button(struct nk_context *ctxP, const char *labelP, bool enabled)
{
bool clicked;

    if( !enabled )
    {
        styleDisableBegin(ctxP);
    }

    clicked = nk_button_label(ctxP, labelP);
    if( !enabled )
    {
        styleDisableEnd(ctxP);
        clicked = false;
    }

    return(clicked);
}

// The strip across the top: what is running, and the run controls.
static void
drawStatus(struct nk_context *ctxP)
{
static const float stripRatios[] = { 0.095f, 0.095f, 0.095f, 0.095f, 0.095f, 0.095f, 0.095f, 0.095f, 0.24f };
const char *panelP, *interfaceP;
char panelBuf[CONF_MAX_VALUE + 1];
char interfaceBuf[CONF_MAX_VALUE + 1];
char usbBuf[CONF_MAX_VALUE + 1];
char t30Buf[CONF_MAX_VALUE + 1];
char frontLabel[64];
bool usb, t30, idle, running;

    panelP = controlChoice("frontpanel", "virtual", panelBuf);
    interfaceP = controlChoice("interface", "web", interfaceBuf);
    usb = !strcmp(controlChoice("usbtape", "n", usbBuf), "y");
    // apps's front end is t30dpy, so t30dpy gets an indicator  of its own only beside gui or web.
    t30 = (strcmp(interfaceP, "apps") && !strcmp(controlChoice("t30dpy", "n", t30Buf), "y"));
    snprintf(frontLabel, sizeof(frontLabel), "%s",
        (!strcmp(interfaceP, "gui")?"pdp1_periphES":(!strcmp(interfaceP, "apps")?"t30dpy":"pdpsrv")));

    // Each indicator as wide as its label, so that six fit across the window.
    nk_layout_row_begin(ctxP, NK_STATIC, ROW_H, (4 + usb + t30));
    indicatorSized(ctxP, "pdp1", (pdp1Count > 0));
    indicatorSized(ctxP, (!strcmp(panelP, "pidp")?"panel_pidp1":"vpanel_pdp1"), (panelCount > 0));
    indicatorSized(ctxP, frontLabel, (frontCount > 0));
    if( t30 )
    {
        indicatorSized(ctxP, "t30dpy", (t30Count > 0));
    }
    if( usb )
    {
        indicatorSized(ctxP, "USB tape monitor", (usbCount > 0));
    }
    indicatorSized(ctxP, "port 1040", portUp);
    nk_layout_row_end(ctxP);

    idle = ((job == JOB_NONE) && (queueCount == 0));
    running = (pdp1Count > 0);
    // Eight buttons, and the rest of the row for the running job and its seconds.
    // Start, Stop and Restart are the processes'; Run, Continue and Halt the machine's panel keys,
    // each offered only in the state the emulator last reported, since a key's effect depends on it.
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 9, stripRatios);
    if( button(ctxP, "Launch", (idle && !running)) )
    {
        queueScript("start");
    }
    if( button(ctxP, "Terminate", (idle && running)) )
    {
        queueScript("stop");
    }
    if( button(ctxP, "Restart", idle) )
    {
        queueScript("restart");
    }
    if( button(ctxP, "Start", (idle && running && (runState == RUN_HALTED))) )
    {
        runKey("run");
    }
    if( button(ctxP, "Continue", (idle && running && (runState == RUN_HALTED))) )
    {
        runKey("cont");
    }
    if( button(ctxP, "Stop", (idle && running && (runState == RUN_RUNNING))) )
    {
        runKey("halt");
    }
    if( button(ctxP, "Reload", (idle && running)) )
    {
        queueScript("reload");
    }
    if( button(ctxP, "Exit", true) )
    {
        requestExit();
    }

    if( job != JOB_NONE )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "%s, %u s", jobLabel, ((SDL_GetTicks() - jobStartMs) / 1000));
    }
    else
    {
        nk_label(ctxP, "", NK_TEXT_LEFT);
    }

    if( exitPending )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, 1);
        nk_label_colored(ctxP, "Exiting when it finishes; Exit again to leave now", NK_TEXT_LEFT,
            styleColors[STYLE_WARNING]);
    }
    else if( statusNote[0] )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, 1);
        nk_label_colored(ctxP, statusNote, NK_TEXT_LEFT, styleColors[STYLE_WARNING]);
    }
}

// Write one start-time choice to pdp1control.config at once.
static void
setControlChoice(const char *nameP, const char *valueP)
{
ConfFile *newP;

    if( !controlCfP || confChangedOnDisk(controlCfP) )
    {
        if( !(newP = confLoad(controlPath)) )
        {
            appError("cannot read %s", controlPath);
            return;
        }
        confFree(controlCfP);
        controlCfP = newP;
    }

    if( !confSet(controlCfP, nameP, valueP) || !confSave(controlCfP) )
    {
        appError("%s: %s", controlPath, controlCfP->errorText);
        return;
    }

    appLog("%s: %s=%s, used at the next start", controlPath, nameP, valueP);
}

// Whether a reload's put-back is waiting, during which no audio command is sent by a click.
static bool
audioRestoring(void)
{
    return( (audioRestore >= 0) || liveRestore );
}

// The audio indicator, for the Control and Live tabs: what the last reply that gave the state said.
// A change made elsewhere is not seen, since asking could start the sound.
static void
audioLamp(struct nk_context *ctxP)
{
    if( pdp1Count == 0 )
    {
        indicator(ctxP, "pidp1 not running", false);
    }
    else if( !portUp )
    {
        indicator(ctxP, "pidp1 not answering", false);
    }
    else
    {
        indicator(ctxP, ((audioState == 1)?"is on":((audioState == 0)?"is off":"not set here yet")),
            (audioState == 1));
    }
}

// The button that turns the sound on or off, for the Control and Live tabs.
static void
audioButton(struct nk_context *ctxP)
{
    if( button(ctxP, ((audioState == 1)?"Turn audio off":"Turn audio on"),
        (portUp && (pdp1Count > 0) && !audioRestoring())) )
    {
        audioCommand((audioState == 1)?"off":"on");
    }
}

// Start a companion window, detached so that it outlives pdp1central; a program that cannot be
// started is named under the strip.
static void
launchCompanion(const char *labelP, char *const argvP[])
{
char error[PATH_MAX + 64];

    if( !launchDetached(argvP, error, sizeof(error)) )
    {
        appError("%s", error);
        return;
    }

    appLog("%s started", labelP);
    statusMs = 0;               // count t30dpy again at once, so its button is disabled
}

// The Companions row: Soroban, the typewriter terminal, t30dpy and the screen console, with the
// commands of their desktop launchers (tty.desktop, t30dpy.desktop) and, for the console,
// pdp1.sh's. There are no indicator for Soroban and the console: lxterminal serves every window from
// one process, so whether one is open cannot be told, and a second click opens a second window.
static void
drawCompanions(struct nk_context *ctxP)
{
static const float companionRatios[] = { 0.25f, 0.13f, 0.13f, 0.13f, 0.36f };
static char *typewriterArgv[] = { "lxterminal", "-e", "telnet localhost 1041", NULL };
static char *consoleArgv[] = { "lxterminal", "-e", "screen -Dr pidp1", NULL };
char *t30dpyArgv[] = { t30dpyPath, NULL };
char interfaceBuf[CONF_MAX_VALUE + 1];
const char *interfaceP;
bool answering;

    // telnet and t30dpy end at once with nothing to connect to, which would look like a fault.
    // pdp1control.sh starts pdp1 in the screen session pidp1, so the console needs only pdp1.
    answering = (portUp && (pdp1Count > 0));
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 5, companionRatios);
    nk_label(ctxP, "Companions", NK_TEXT_LEFT);
    if( button(ctxP, "Soroban", answering) )
    {
        launchCompanion("Soroban", typewriterArgv);
    }
    // pdp1control.sh never starts a second t30dpy, and neither does this.
    if( button(ctxP, "t30dpy", (answering && (t30Count == 0))) )
    {
        launchCompanion("t30dpy", t30dpyArgv);
    }
    if( button(ctxP, "pdp1 monitor", (pdp1Count > 0)) )
    {
        launchCompanion("Console", consoleArgv);
    }

    // The emulator serves the display to the last client to connect, so t30dpy takes it.
    interfaceP = controlChoice("interface", "web", interfaceBuf);
    if( pdp1Count == 0 )
    {
        nk_label(ctxP, "pidp1 not running", NK_TEXT_LEFT);
    }
    else if( !portUp )
    {
        nk_label(ctxP, "pidp1 not answering", NK_TEXT_LEFT);
    }
    else if( t30Count > 0 )
    {
        nk_label(ctxP, "t30dpy is running", NK_TEXT_LEFT);
    }
    else
    {
        nk_label(ctxP, (!strcmp(interfaceP, "gui")?"t30dpy takes the gui's display" :
            (!strcmp(interfaceP, "web")?"t30dpy takes the browser's display":"")), NK_TEXT_LEFT);
    }
}

// The note beside the "Also launch:" boxes: who has the display and who the typewriter. The
// emulator serves each to one client: the display to the last to connect, the typewriter to
// the first, refusing the rest. gui is neither apps nor web; there Soroban is never started.
static const char *
alsoLaunchNote(bool apps, bool web, bool t30, bool soroban)
{
    if( apps )
    {
        return("apps starts t30dpy");
    }
    if( !web )
    {
        return(t30 ? "t30dpy has the display; the gui has the typewriter" : "the gui has the typewriter");
    }
    if( t30 && soroban )
    {
        return("browser takes the display; Soroban has the typewriter");
    }
    if( t30 )
    {
        return("the browser display takes it while open");
    }
    return(soroban ? "Soroban keeps the typewriter from the browser" : "");
}

// The Control tab: start-time choices, paper tape, audio, the companions and the window's colors.
static void
drawControl(struct nk_context *ctxP)
{
static const float audioRatios[] = { 0.25f, 0.25f, 0.25f };
static const char *interfaces[] = { "gui", "web", "apps" };
static const char *panels[] = { "pidp", "virtual" };
static const char *panelLabels[] = { "PiDP-1 hardware", "virtual" };
static const char *usbs[] = { "y", "n" };
static const char *usbLabels[] = { "yes", "no" };
static const float choiceRatios[] = { 0.25f, 0.25f, 0.50f };    // a label, a control, a note
static const float alsoRatios[] = { 0.25f, 0.125f, 0.125f, 0.50f }; // two boxes in a control's room
float ratios[MAX_SCHEMES + 1];
char valueBuf[CONF_MAX_VALUE + 1];
const char *whyP, *nameP, *withP;
nk_bool t30, soroban;
bool idle, apps, web, gui;
int i, count;

    idle = ((job == JOB_NONE) && (queueCount == 0));

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_label(ctxP, "Start-time choices, used at the next start", NK_TEXT_LEFT);

    // Each is a set of radio buttons; one that becomes selected is written at once.
    controlChoice("interface", "web", valueBuf);
    nk_layout_row_dynamic(ctxP, ROW_H, 4);
    nk_label(ctxP, "Interface", NK_TEXT_LEFT);
    for( i = 0; i < 3; i++ )
    {
        if( nk_option_label(ctxP, interfaces[i], !strcmp(valueBuf, interfaces[i])) && strcmp(valueBuf, interfaces[i]) )
        {
            setControlChoice("interface", interfaces[i]);
        }
    }

    // t30dpy beside the gui or web front end; apps starts it anyway. Soroban, the typewriter
    // terminal, beside web or apps; gui's window takes the typewriter at its start and quits
    // without it, so the box is disabled there, its value kept for a switch back.
    apps = !strcmp(controlChoice("interface", "web", valueBuf), "apps");
    web = !strcmp(valueBuf, "web");
    gui = !strcmp(valueBuf, "gui");
    t30 = (apps || !strcmp(controlChoice("t30dpy", "n", valueBuf), "y"));
    soroban = !strcmp(controlChoice("soroban", "n", valueBuf), "y");
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, alsoRatios);
    nk_label(ctxP, "Also launch:", NK_TEXT_LEFT);
    if( apps )
    {
        styleDisableBegin(ctxP);
    }
    if( nk_checkbox_label(ctxP, "t30dpy", &t30) && !apps )
    {
        setControlChoice("t30dpy", (t30?"y":"n"));
    }
    if( apps )
    {
        styleDisableEnd(ctxP);
    }
    if( gui )
    {
        styleDisableBegin(ctxP);
    }
    if( nk_checkbox_label(ctxP, "Soroban", &soroban) && !gui )
    {
        setControlChoice("soroban", (soroban?"y":"n"));
    }
    if( gui )
    {
        styleDisableEnd(ctxP);
    }
    nk_label(ctxP, alsoLaunchNote(apps, web, t30, soroban), NK_TEXT_LEFT);

    controlChoice("frontpanel", "virtual", valueBuf);
    nk_layout_row_dynamic(ctxP, ROW_H, 4);
    nk_label(ctxP, "Front panel", NK_TEXT_LEFT);
    for( i = 0; i < 2; i++ )
    {
        if( nk_option_label(ctxP, panelLabels[i], !strcmp(valueBuf, panels[i])) && strcmp(valueBuf, panels[i]) )
        {
            setControlChoice("frontpanel", panels[i]);
        }
    }
    nk_label(ctxP, "", NK_TEXT_LEFT);

    controlChoice("usbtape", "n", valueBuf);
    nk_layout_row_dynamic(ctxP, ROW_H, 4);
    nk_label(ctxP, "USB paper tape", NK_TEXT_LEFT);
    for( i = 0; i < 2; i++ )
    {
        if( nk_option_label(ctxP, usbLabels[i], !strcmp(valueBuf, usbs[i])) && strcmp(valueBuf, usbs[i]) )
        {
            setControlChoice("usbtape", usbs[i]);
        }
    }
    nk_label(ctxP, "", NK_TEXT_LEFT);

    // Fast load: fastload puts a tape straight into the running pdp-1's memory and starts it;
    // ovlload writes its drum overlays first.
    nk_layout_row_dynamic(ctxP, 12, 1);
    nk_spacing(ctxP, 1);
    whyP = fastLoadBlocked();
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, choiceRatios);
    nk_label(ctxP, "Fast load", NK_TEXT_LEFT);
    if( button(ctxP, "Load...", (idle && !whyP)) )
    {
        startDialog(JOB_ASK_LOAD);
    }
    nameP = (loadPath[0]?baseName(loadPath):"");
    withP = (loadOvlPath[0]?" with overlays":"");
    if( (job == JOB_COMMAND) && ((command == CMD_FASTLOAD) || (command == CMD_OVLLOAD)) )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "loading %s%s", nameP, withP);
    }
    else if( whyP )
    {
        nk_label(ctxP, whyP, NK_TEXT_LEFT);
    }
    else if( loadResult == 0 )
    {
        nk_label(ctxP, "none loaded yet", NK_TEXT_LEFT);
    }
    else
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "last: %s%s, %s", nameP, withP, ((loadResult == 1)?"started" :
            ((loadResult == 2)?"loaded, not started":"failed")));
    }

    // A row of its own, since the note does not fit beside the button.
    if( loadOverwrote && !((job == JOB_COMMAND) && ((command == CMD_FASTLOAD) || (command == CMD_OVLLOAD))) )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, 1);
        nk_label_colored(ctxP, "The last load wrote over another tool's data; see the Log tab.",
            NK_TEXT_LEFT, styleColors[STYLE_WARNING]);
    }

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_label(ctxP, "Paper tape reader", NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctxP, ROW_H, 3);
    if( button(ctxP, "Mount...", idle) )
    {
        startDialog(JOB_ASK_MOUNT);
    }
    if( button(ctxP, "Remount last", (idle && lastMountPath[0])) )
    {
        mountTape(lastMountPath);
    }
    if( button(ctxP, "Unmount", idle) && sendTape("r") )
    {
        mountedPath[0] = '\0';
        mountKnown = true;
    }
    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    if( !mountKnown )
    {
        nk_label(ctxP, "Mounted: not known", NK_TEXT_LEFT);
    }
    else if( mountedPath[0] )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "Mounted by pdp1central: %s", mountedPath);
    }
    else
    {
        nk_label(ctxP, "Unmounted by pdp1central", NK_TEXT_LEFT);
    }

    nk_layout_row_dynamic(ctxP, 12, 1);
    nk_spacing(ctxP, 1);
    // The button on the heading's row, which keeps the tab within the window's height.
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, choiceRatios);
    nk_label(ctxP, "Paper tape punch", NK_TEXT_LEFT);
    if( button(ctxP, "Save punch to...", idle) )
    {
        startDialog(JOB_ASK_PUNCH);
    }
    nk_label(ctxP, (((job == JOB_COMMAND) && (command == CMD_SAVEPUNCH))?"saving":""), NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_labelf(ctxP, NK_TEXT_LEFT, "Last saved to: %s", (punchPath[0]?punchPath:"not saved by pdp1central yet"));

    // The live sound, as pdp1audio on and off turn it; the audio enabled setting only allows it.
    nk_layout_row_dynamic(ctxP, 12, 1);
    nk_spacing(ctxP, 1);
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, audioRatios);    // in line with the options above
    nk_label(ctxP, "Audio", NK_TEXT_LEFT);
    audioLamp(ctxP);
    audioButton(ctxP);

    // Audio, the companions and the colors as one group, with no space between them, so that
    // the tab still fits with an error line under the strip.
    drawCompanions(ctxP);

    // Option buttons, not a drop-down: at the foot of the tab a drop-down's list would run off
    // the bottom of the window. No heading row of its own, for the same reason.
    for( count = 0; (count < MAX_SCHEMES) && styleSchemeName(count); count++ )
    {
    }
    ratios[0] = 0.25f;
    for( i = 1; i <= count; i++ )
    {
        ratios[i] = (0.75f / count);
    }
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, (count + 1), ratios);
    nk_label(ctxP, "Window colors", NK_TEXT_LEFT);
    for( i = 0; i < count; i++ )
    {
        if( nk_option_label(ctxP, styleSchemeName(i), (i == styleCurrent())) && (i != styleCurrent()) )
        {
            // Applied before the next frame is drawn, not while this one is half drawn.
            snprintf(pendingScheme, sizeof(pendingScheme), "%s", styleSchemeName(i));
        }
    }
    if( styleOverrides > 0 )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, 1);
        nk_labelf(ctxP, NK_TEXT_LEFT, "Changed by %d color line%s in pdp1central.config", styleOverrides,
            ((styleOverrides == 1)?"":"s"));
    }
}

// A starting value for a setting whose "default" box is being unchecked.
static void
startingValue(const SchemaEntry *entryP, char *outP, size_t outLen)
{
    if( strcmp(entryP->defaultText, "-") )
    {
        snprintf(outP, outLen, "%s", entryP->defaultText);
        if( (entryP->type == SCHEMA_BOOL) )
        {
            snprintf(outP, outLen, "%s", (schemaIsOn(entryP->defaultText)?"on":"off"));
        }
        else if( (entryP->type == SCHEMA_FLOAT) && !strchr(outP, '.') )
        {
            formatFloat(atof(entryP->defaultText), outP, outLen);
        }
        return;
    }

    switch( entryP->type )
    {
    case SCHEMA_BOOL:
        snprintf(outP, outLen, "off");
        break;
    case SCHEMA_FLOAT:
        formatFloat((entryP->hasRange?entryP->rangeLow:1.0), outP, outLen);
        break;
    case SCHEMA_TEXT:
        snprintf(outP, outLen, "0");
        break;
    case SCHEMA_CHOICE:
        if( !schemaChoiceAt(entryP, 0, outP, outLen) )
        {
            snprintf(outP, outLen, "0");
        }
        break;
    default:
        snprintf(outP, outLen, "%d", (entryP->hasRange?(int)entryP->rangeLow:0));
        break;
    }
}

// Set a value in the edited file after checking it against the schema.
static void
editSet(const SchemaEntry *entryP, const char *nameP, const char *valueP)
{
char error[256];

    if( entryP && !schemaCheck(entryP, valueP, error, sizeof(error)) )
    {
        appError("%s", error);
        return;
    }

    if( !confSet(editCfP, nameP, valueP) )
    {
        appError("%s: %s", nameP, editCfP->errorText);
    }
}

// Whether text is a whole number, or a number with at most one '.', for the property widgets.
static bool
parsesAs(const char *textP, bool integerOnly)
{
char *endP;

    if( !*textP )
    {
        return(false);
    }

    if( integerOnly )
    {
        strtol(textP, &endP, 10);
    }
    else
    {
        strtod(textP, &endP);
    }

    return(*endP == '\0');
}

// A text field for a value; the value is set when Enter is pressed or the field is left.
static void
valueField(struct nk_context *ctxP, int index, const SchemaEntry *entryP, const char *nameP, const char *valueP)
{
nk_flags flags;

    if( index != activeEdit )
    {
        snprintf(editBufsP[index], (CONF_MAX_VALUE + 1), "%s", (valueP?valueP:""));
    }

    flags = nk_edit_string_zero_terminated(ctxP, (NK_EDIT_FIELD | NK_EDIT_SIG_ENTER), editBufsP[index],
        (CONF_MAX_VALUE + 1), nk_filter_default);
    if( flags & NK_EDIT_ACTIVE )
    {
        activeEdit = index;
    }

    if( (flags & (NK_EDIT_COMMITED | NK_EDIT_DEACTIVATED)) && (index == activeEdit) )
    {
        activeEdit = -1;
        if( valuesDiffer(valueP, editBufsP[index]) && editBufsP[index][0] )
        {
            editSet(entryP, nameP, editBufsP[index]);
        }
    }
}

// A choice setting's values, split into choicesP; returns how many.
// The widest value's text width goes to *widestP.
static int
splitChoices(struct nk_context *ctxP, const SchemaEntry *entryP, char choicesP[][sizeof(entryP->rangeStr)],
    float *widestP)
{
const struct nk_user_font *fontP;
float width;
int n;

    fontP = ctxP->style.font;
    *widestP = 0.0f;
    for( n = 0; (n < CHOICE_MAX) && schemaChoiceAt(entryP, n, choicesP[n], sizeof(choicesP[n])); n++ )
    {
        width = fontP->width(fontP->userdata, fontP->height, choicesP[n], (int)strlen(choicesP[n]));
        if( width > *widestP )
        {
            *widestP = width;
        }
    }

    return(n);
}

// One row of the settings editor: name, control, "default" box, when it applies.
// A choice's control is a row of option buttons, not a drop-down: a combo's list opens only
// downward, and in this scrolling group a row near the bottom would have it cut off by the
// window. A choice with too many values to fit as buttons gets the drop-down anyway.
static void
drawSettingRow(struct nk_context *ctxP, int index, const SchemaEntry *entryP, const char *nameP)
{
static const float ratios[] = { 0.24f, 0.36f, 0.12f, 0.28f };
float choiceRatios[3 + CHOICE_BUTTONS_MAX];
char choices[CHOICE_MAX][sizeof(entryP->rangeStr)];
const char *choicePs[CHOICE_MAX];
char valueBuf[CONF_MAX_VALUE + 1];
char newValue[CONF_MAX_VALUE + 1];
char label[CONF_MAX_VALUE + 2];
struct nk_rect bounds;
const char *valueP;
nk_bool isDefault, wasDefault, on;
bool readOnly, buttons;
int intValue, newInt, choiceCount, choiceIndex, picked, i;
float widest, needed, spacing, space4, spaceN, buttonWidth;
double floatValue, newFloat;

    valueP = getValue(editCfP, nameP, valueBuf);
    readOnly = (entryP && (entryP->applies == APPLIES_NONE));

    // A choice the file sets to one of its values gets the picker; any other value is shown in
    // the text field, so a hand-edited one can be seen and corrected.
    choiceCount = 0;
    choiceIndex = -1;
    buttons = false;
    spaceN = space4 = buttonWidth = 0.0f;
    if( entryP && (entryP->type == SCHEMA_CHOICE) && valueP && !readOnly &&
        ((choiceIndex = schemaChoiceIndex(entryP, valueP)) >= 0) )
    {
        choiceCount = splitChoices(ctxP, entryP, choices, &widest);

        // Nuklear shares a row's width less the gaps between its columns by the ratios, so a
        // row with more columns has less to share. The ratios below put the name, default and
        // applies columns where a four-column row has them, and the buttons, gaps included,
        // fill the value column.
        spacing = ctxP->style.window.spacing.x;
        space4 = (nk_layout_widget_bounds(ctxP).w - (3.0f * spacing));
        spaceN = (nk_layout_widget_bounds(ctxP).w - ((2 + choiceCount) * spacing));
        buttonWidth = (((ratios[1] * space4) - ((choiceCount - 1) * spacing)) / choiceCount);

        // Each button is its circle, the gap and the text.
        needed = (widest + ctxP->style.font->height + ctxP->style.option.spacing +
            (2.0f * ctxP->style.option.padding.x));
        buttons = ((choiceCount <= CHOICE_BUTTONS_MAX) && (spaceN > 0.0f) && (buttonWidth >= needed));
    }

    if( buttons )
    {
        choiceRatios[0] = ((ratios[0] * space4) / spaceN);
        for( i = 0; i < choiceCount; i++ )
        {
            choiceRatios[1 + i] = (buttonWidth / spaceN);
        }
        choiceRatios[1 + choiceCount] = ((ratios[2] * space4) / spaceN);
        choiceRatios[2 + choiceCount] = ((ratios[3] * space4) / spaceN);
        nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, (3 + choiceCount), choiceRatios);
    }
    else
    {
        nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, ratios);
    }

    // The name, or its label, with the summary as its tooltip; a label's tooltip also gives the
    // name, since that is what the file holds.
    bounds = nk_widget_bounds(ctxP);
    if( valuesDiffer(getValue(diskCfP, nameP, newValue), valueP) )
    {
        nk_labelf_colored(ctxP, NK_TEXT_LEFT, styleColors[STYLE_CHANGED], "%s *",
            (entryP?schemaDisplayName(entryP):nameP));
    }
    else
    {
        nk_label(ctxP, (entryP?schemaDisplayName(entryP):nameP), NK_TEXT_LEFT);
    }
    if( entryP && nk_input_is_mouse_hovering_rect(&ctxP->input, bounds) )
    {
        if( entryP->label[0] )
        {
            nk_tooltipf(ctxP, "%s in the file: %s", entryP->name, entryP->summary);
        }
        else
        {
            nk_tooltip(ctxP, entryP->summary);
        }
    }

    // The control, for a value the file sets.
    snprintf(label, sizeof(label), "#%s", nameP);
    if( !valueP )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "default: %s", ((entryP && strcmp(entryP->defaultText, "-")) ?
            entryP->defaultText:"built-in"));
    }
    else if( readOnly )
    {
        nk_label(ctxP, valueP, NK_TEXT_LEFT);
    }
    else if( buttons )
    {
        for( i = 0; i < choiceCount; i++ )
        {
            if( nk_option_label(ctxP, choices[i], (i == choiceIndex)) && (i != choiceIndex) )
            {
                editSet(entryP, nameP, choices[i]);
            }
        }
    }
    else if( choiceIndex >= 0 )
    {
        for( i = 0; i < choiceCount; i++ )
        {
            choicePs[i] = choices[i];
        }
        picked = nk_combo(ctxP, choicePs, choiceCount, choiceIndex, ROW_H,
            nk_vec2(nk_widget_width(ctxP), (float)(8 * (ROW_H + 4))));
        if( picked != choiceIndex )
        {
            editSet(entryP, nameP, choices[picked]);
        }
    }
    else if( !entryP || (entryP->type == SCHEMA_TEXT) )
    {
        valueField(ctxP, (entryP?(int)(entryP - schemaP->entriesP):index), entryP, nameP, valueP);
    }
    else if( entryP->type == SCHEMA_BOOL )
    {
        // The tick shows the state, so the words say what a click does; "on" beside an unticked
        // box read as the state.
        on = schemaIsOn(valueP);
        if( nk_checkbox_label(ctxP, (on?"click to turn off":"click to turn on"), &on) )
        {
            editSet(entryP, nameP, (on?"on":"off"));
        }
    }
    else if( ((entryP->type == SCHEMA_INT) || ((entryP->type == SCHEMA_PORT) && strcmp(valueP, "off"))) &&
        parsesAs(valueP, true) )
    {
        intValue = atoi(valueP);
        newInt = nk_propertyi(ctxP, label, (entryP->hasRange?(int)entryP->rangeLow:-1000000000), intValue,
            (entryP->hasRange?(int)entryP->rangeHigh:1000000000), 1, 1.0f);
        if( newInt != intValue )
        {
            snprintf(newValue, sizeof(newValue), "%d", newInt);
            editSet(entryP, nameP, newValue);
        }
    }
    else if( (entryP->type == SCHEMA_FLOAT) && parsesAs(valueP, false) )
    {
        floatValue = atof(valueP);
        newFloat = nk_propertyd(ctxP, label, (entryP->hasRange?entryP->rangeLow:-1e9), floatValue,
            (entryP->hasRange?entryP->rangeHigh:1e9), 0.01, 0.005f);
        if( newFloat != floatValue )
        {
            formatFloat(newFloat, newValue, sizeof(newValue));
            editSet(entryP, nameP, newValue);
        }
    }
    else
    {
        // "off" for a port, or a value that is not a number: edit it as text.
        valueField(ctxP, (int)(entryP - schemaP->entriesP), entryP, nameP, valueP);
    }

    // The "default" box: checked means no active line, so the reader uses its default.
    isDefault = (valueP == NULL);
    wasDefault = isDefault;
    if( readOnly )
    {
        styleDisableBegin(ctxP);
    }
    nk_checkbox_label(ctxP, "default", &isDefault);
    if( readOnly )
    {
        styleDisableEnd(ctxP);
    }
    else if( isDefault && !wasDefault )
    {
        if( !confUnset(editCfP, nameP) )
        {
            appError("%s: %s", nameP, editCfP->errorText);
        }
    }
    else if( !isDefault && wasDefault && entryP )
    {
        startingValue(entryP, newValue, sizeof(newValue));
        editSet(entryP, nameP, newValue);
    }

    // A sticky setting going back to its default needs a restart too, but that is said after Save,
    // when it happens, not on every row.
    if( !entryP )
    {
        nk_label(ctxP, "not in the schema", NK_TEXT_LEFT);
    }
    else if( entryP->applies == APPLIES_PROGRAM )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "when %s restarts", entryP->reader);
    }
    else
    {
        nk_label(ctxP, schemaAppliesText(entryP->applies), NK_TEXT_LEFT);
    }
}

// Save pidp1.config, then reload what is running as far as the changes allow.
static void
saveSettings(void)
{
Changes changes;
char names[400];
char diskBuf[CONF_MAX_VALUE + 1];
char editBuf[CONF_MAX_VALUE + 1];
const SchemaEntry *entryP;
size_t len;
int i;

    changes = countChanges();
    if( !confSave(editCfP) )
    {
        appError("not saved: %s", editCfP->errorText);
        return;
    }

    appLog("saved %s, %d change%s", configPath, changes.total, ((changes.total == 1)?"":"s"));

    // Name the changes a reload does not apply.
    names[0] = '\0';
    len = 0;
    for( i = 0; i < schemaP->count; i++ )
    {
        entryP = &schemaP->entriesP[i];
        if( valuesDiffer(getValue(diskCfP, entryP->name, diskBuf), getValue(editCfP, entryP->name, editBuf)) &&
            ((entryP->applies == APPLIES_RESTART) || (entryP->applies == APPLIES_PROGRAM) ||
            (entryP->sticky && !confGet(editCfP, entryP->name))) && (len < (sizeof(names) - 80)) )
        {
            len += snprintf(names + len, (sizeof(names) - len), "%s%s%s%s%s", (len?", ":""),
                schemaDisplayName(entryP), ((entryP->applies == APPLIES_PROGRAM)?" (restart ":""),
                ((entryP->applies == APPLIES_PROGRAM)?entryP->reader:""),
                ((entryP->applies == APPLIES_PROGRAM)?")":""));
        }
    }

    savedNeedsRestart = ((changes.restart > 0) && (pdp1Count > 0));
    if( names[0] || (changes.restart > 0) )
    {
        snprintf(savedNote, sizeof(savedNote), "Saved. Not applied until a restart: %s%s", names,
            (otherCount && (changes.restart > 0) && !names[0])?"settings not in the schema":"");
    }
    else
    {
        savedNote[0] = '\0';
    }

    confFree(diskCfP);
    diskCfP = confCopy(editCfP);
    diskConflict = false;

    // A run setting is reread by its plugin as the machine next runs, from the file pdp1 reloads.
    if( ((changes.reload + changes.run) > 0) && (pdp1Count > 0) )
    {
        queueScript("reload");
    }
    if( (changes.panel > 0) && (procCount("panel_pidp1") > 0) )
    {
        queueScript("reloadpanel");
    }
}

// The Settings tab: a sub-tab per group, a row per setting, and Save/Revert with a count.
static void
drawSettings(struct nk_context *ctxP, float height)
{
static const float footerRatios[] = { 0.18f, 0.18f, 0.64f };
ConfFile *newP;
Changes changes;
const SchemaEntry *entryP;
const char *sep;
char count[160];
size_t len;
bool idle;
int i;

    idle = ((job == JOB_NONE) && (queueCount == 0));

    if( !diskCfP->existed && (editCfP->lineCount == 0) )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, 1);
        nk_labelf(ctxP, NK_TEXT_LEFT, "There is no %s.", configPath);
        nk_layout_row_dynamic(ctxP, ROW_H, 3);
        if( nk_button_label(ctxP, "Start from pidp1.config.example") )
        {
            if( (newP = confLoad(examplePath)) && confRetarget(newP, configPath) )
            {
                confFree(editCfP);
                editCfP = newP;
                refreshOtherNames();
            }
            else
            {
                confFree(newP);
                appError("cannot read %s", examplePath);
            }
        }
        return;
    }

    if( diskConflict )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, 3);
        nk_label_colored(ctxP, "pidp1.config changed on disk.", NK_TEXT_LEFT, styleColors[STYLE_WARNING]);
        if( nk_button_label(ctxP, "Reload it, drop my edits") )
        {
            loadConfig();
        }
        if( nk_button_label(ctxP, "Keep my edits") && (newP = confLoad(configPath)) )
        {
            // The new file on disk becomes what the edits are counted against.
            confFree(diskCfP);
            diskCfP = newP;
            diskConflict = false;
        }
    }

    // The group sub-tabs.
    nk_layout_row_dynamic(ctxP, ROW_H, GROUP_COUNT);
    for( i = 0; i < GROUP_COUNT; i++ )
    {
        if( nk_select_label(ctxP, groupNames[i], NK_TEXT_CENTERED, (group == i)) )
        {
            group = i;
        }
    }

    // The rows, scrolling.
    // Everything below the sub-tabs but the footer rows.
    nk_layout_row_dynamic(ctxP, (height - (2 * (ROW_H + 4)) - 8 - (diskConflict?(ROW_H + 4):0) -
        (savedNote[0]?(ROW_H + 4):0)), 1);
    if( nk_group_begin(ctxP, "settingrows", NK_WINDOW_BORDER) )
    {
        if( group == GROUP_OTHER )
        {
            if( otherCount == 0 )
            {
                nk_layout_row_dynamic(ctxP, ROW_H, 1);
                nk_label(ctxP, "pidp1.config sets no other settings.", NK_TEXT_LEFT);
            }
            for( i = 0; i < otherCount; i++ )
            {
                drawSettingRow(ctxP, (schemaP->count + i), NULL, otherNames[i]);
            }
        }
        else
        {
            for( i = 0; i < schemaP->count; i++ )
            {
                entryP = &schemaP->entriesP[i];
                if( !strcmp(entryP->group, groupNames[group]) )
                {
                    drawSettingRow(ctxP, i, entryP, entryP->name);
                }
            }
        }
        nk_group_end(ctxP);
    }

    // Save, Revert and the count.
    changes = countChanges();
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, footerRatios);
    if( button(ctxP, "Save", ((changes.total > 0) && idle)) )
    {
        saveSettings();
    }
    if( button(ctxP, "Revert", (changes.total > 0)) )
    {
        confFree(editCfP);
        editCfP = confCopy(diskCfP);
        refreshOtherNames();
    }
    // "3 changes: 2 on save, 1 needs a restart", naming only the kinds there are.
    len = (size_t)snprintf(count, sizeof(count), "%d change%s", changes.total, ((changes.total == 1)?"":"s"));
    sep = ": ";
    if( (changes.reload + changes.panel) > 0 )
    {
        len += snprintf(count + len, (sizeof(count) - len), "%s%d on save", sep, (changes.reload + changes.panel));
        sep = ", ";
    }
    if( changes.run > 0 )
    {
        len += snprintf(count + len, (sizeof(count) - len), "%s%d at the next run", sep, changes.run);
        sep = ", ";
    }
    if( (changes.restart + changes.program) > 0 )
    {
        len += snprintf(count + len, (sizeof(count) - len), "%s%d need%s a restart", sep,
            (changes.restart + changes.program), (((changes.restart + changes.program) == 1)?"s":""));
        sep = ", ";
    }
    if( changes.ignored > 0 )
    {
        snprintf(count + len, (sizeof(count) - len), "%s%d ignored", sep, changes.ignored);
    }
    nk_label(ctxP, ((changes.total == 0)?"no changes":count), NK_TEXT_LEFT);

    if( savedNote[0] )
    {
        nk_layout_row_dynamic(ctxP, ROW_H, (savedNeedsRestart?3:2));
        nk_label_colored(ctxP, savedNote, NK_TEXT_LEFT, styleColors[STYLE_CHANGED]);
        if( savedNeedsRestart && button(ctxP, "Restart now", idle) )
        {
            queueScript("restart");
            savedNeedsRestart = false;
        }
        if( nk_button_label(ctxP, "Dismiss") )
        {
            savedNote[0] = '\0';
        }
    }
}

// The Log tab: script output, port replies and errors, newest last.
static void
drawLog(struct nk_context *ctxP, float height)
{
int i;

    nk_layout_row_dynamic(ctxP, (height - (ROW_H + 8)), 1);
    if( nk_group_begin(ctxP, "logrows", NK_WINDOW_BORDER) )
    {
        nk_layout_row_dynamic(ctxP, 18, 1);
        for( i = 0; i < logCount; i++ )
        {
            nk_label(ctxP, logLinesP[(logFirst + i) % LOG_LINES], NK_TEXT_LEFT);
        }
        nk_group_end(ctxP);
    }
}

// Fit textP into width pixels for a label, keeping its end, the file name, and putting "..."
// where the front was cut. outP holds outLen bytes.
static void
fitTail(struct nk_context *ctxP, const char *textP, float width, char *outP, size_t outLen)
{
const struct nk_user_font *fontP;
size_t len, skip;

    fontP = ctxP->style.font;
    len = strlen(textP);
    outP[0] = '\0';             // an empty text never enters the loop, and the caller draws outP
    width -= 8;                 // the label's own padding
    for( skip = 0; skip < len; skip++ )
    {
        if( snprintf(outP, outLen, "%s%s", (skip?"...":""), (textP + skip)) >= (int)outLen )
        {
            continue;           // not even the buffer holds it
        }

        if( fontP->width(fontP->userdata, fontP->height, outP, (int)strlen(outP)) <= width )
        {
            return;
        }
    }
}

// Whether a folder is open in a library's list.
static bool
libFolderOpen(const LibView *viewP, const char *pathP)
{
int i;

    for( i = 0; i < viewP->openCount; i++ )
    {
        if( !strcmp(viewP->openP[i], pathP) )
        {
            return(true);
        }
    }

    return(false);
}

// A library's list in a box height pixels high: a row per entry, indented by its depth, a folder
// with a + or - that opens or closes it, and a click choosing the entry. A missing path is shown
// grayed, and a folder's entries past LIB_FOLDER_MAX are counted. Returns true when the choice
// changed.
static bool
drawLibraryList(struct nk_context *ctxP, LibView *viewP, const char *idP, float height)
{
const LibEntry *entryP;
struct nk_style_selectable saved;
struct nk_rect bounds;
char text[PATH_MAX + 16];
char shown[PATH_MAX + 16];
char path[PATH_MAX];
float ratios[3];                // the indent, the + or -, the entry; nk_layout_row keeps a pointer for the row
nk_bool chosen;
bool changed;
int i;

    changed = false;
    path[0] = '\0';
    nk_layout_row_dynamic(ctxP, height, 1);
    if( !nk_group_begin(ctxP, idP, NK_WINDOW_BORDER) )
    {
        return(false);
    }

    if( viewP->lib.count == 0 )
    {
        nk_layout_row_dynamic(ctxP, LIB_ROW_H, 1);
        nk_labelf(ctxP, NK_TEXT_LEFT, "nothing yet: no %s files in %s and no index lines", viewP->lib.extP,
            viewP->lib.dirP);
    }

    for( i = 0; i < viewP->lib.count; i++ )
    {
        entryP = &viewP->lib.entriesP[i];
        ratios[0] = (0.01f + (0.03f * (float)((entryP->depth < 10)?entryP->depth:10)));
        ratios[1] = 0.04f;
        ratios[2] = (0.94f - ratios[0]);
        nk_layout_row(ctxP, NK_DYNAMIC, LIB_ROW_H, 3, ratios);
        nk_spacing(ctxP, 1);
        if( entryP->kind == LIB_FOLDER )
        {
            // The click is acted on after the list, which toggleFolder reads again.
            if( nk_button_label(ctxP, (libFolderOpen(viewP, entryP->pathP)?"-":"+")) )
            {
                snprintf(path, sizeof(path), "%s", entryP->pathP);
            }
        }
        else
        {
            nk_spacing(ctxP, 1);
        }

        if( entryP->kind == LIB_MORE )
        {
            nk_labelf(ctxP, NK_TEXT_LEFT, "... and %d more, not listed", entryP->more);
            continue;
        }

        snprintf(text, sizeof(text), "%s%s", entryP->textP, ((entryP->kind == LIB_MISSING)?"  (missing)":""));
        bounds = nk_widget_bounds(ctxP);
        fitTail(ctxP, text, bounds.w, shown, sizeof(shown));
        chosen = ((entryP->line == viewP->selLine) && !strcmp(entryP->pathP, viewP->selPath));
        saved = ctxP->style.selectable;
        if( entryP->kind == LIB_MISSING )
        {
            ctxP->style.selectable.text_normal = styleColors[STYLE_DISABLED_TEXT];
            ctxP->style.selectable.text_hover = styleColors[STYLE_DISABLED_TEXT];
        }
        if( nk_selectable_label(ctxP, shown, NK_TEXT_LEFT, &chosen) && chosen )
        {
            snprintf(viewP->selPath, sizeof(viewP->selPath), "%s", entryP->pathP);
            viewP->selLine = entryP->line;
            viewP->deleteAsking = false;    // the question was for the entry chosen before
            changed = true;
        }
        ctxP->style.selectable = saved;
        if( nk_input_is_mouse_hovering_rect(&ctxP->input, bounds) && (strcmp(shown, text) || (entryP->depth > 0)) )
        {
            nk_tooltip(ctxP, entryP->pathP);
        }
    }
    nk_group_end(ctxP);

    if( path[0] )
    {
        toggleFolder(viewP, path);
    }

    return(changed);
}

// The buttons every library has: Add file..., Add folder..., and Delete entry, which takes out an
// index.txt line, or for an image in the library folder that no line names, asks to delete the
// file. The row is begun by the caller, with three cells for these.
static void
drawLibraryButtons(struct nk_context *ctxP, LibView *viewP, bool enabled)
{
const LibEntry *entryP;
bool deletable;

    entryP = selectedEntry(viewP);
    deletable = (entryP && ((entryP->line >= 0) ||
        ((entryP->kind == LIB_IMAGE) && libInFolder(&viewP->lib, entryP->pathP))));
    if( button(ctxP, "Add file...", enabled) )
    {
        askViewP = viewP;
        startDialog(JOB_ASK_LIBFILE);
    }
    if( button(ctxP, "Add folder...", enabled) )
    {
        askViewP = viewP;
        startDialog(JOB_ASK_LIBFOLDER);
    }
    if( button(ctxP, "Delete entry", (enabled && deletable)) )
    {
        libraryDeleteChosen(viewP);
    }
}

// Delete entry's question, while it is asked: the file it would delete, Delete file and Cancel.
// A row of its own, above the tab's buttons.
static void
drawDeleteQuestion(struct nk_context *ctxP, LibView *viewP, bool idle)
{
static const float askRatios[] = { 0.69f, 0.15f, 0.15f };

    if( !viewP->deleteAsking )
    {
        return;
    }

    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, askRatios);
    nk_labelf_colored(ctxP, NK_TEXT_LEFT, styleColors[STYLE_WARNING], "Delete the file %s? It cannot be recovered.",
        (viewP->deletePath + strlen(viewP->lib.dirP) + 1));
    if( button(ctxP, "Delete file", idle) )
    {
        viewP->deleteAsking = false;
        libraryDeleteFile(viewP);
    }
    if( button(ctxP, "Cancel", idle) )
    {
        viewP->deleteAsking = false;
        appLog("%s not deleted", viewP->deletePath);
    }
}

// The Drums tab: Drums/ and its index.txt, what the chosen image holds, and Pick and Save drum.
// Pick sets drumfile; with no drumfile it first keeps the drum in pdp23drum.bak and asks whether
// to save it (owner, D1).
static void
drawDrums(struct nk_context *ctxP, float height)
{
static const float splitRatios[] = { 0.62f, 0.38f };
static const float askRatios[] = { 0.55f, 0.15f, 0.15f, 0.15f };
static const float holdsRatios[] = { 0.99f };
char current[CONF_MAX_VALUE + 1];
const LibEntry *entryP;
const char *lineP, *nlP, *currentP;
float listH;
bool idle, canAct, haveDrum;
int rows;

    idle = ((job == JOB_NONE) && (queueCount == 0));
    canAct = (idle && !drumAsking && !drumView.deleteAsking);   // a question is answered before anything else is done
    haveDrum = (access(drumPath, F_OK) == 0);
    entryP = selectedEntry(&drumView);

    // The list gets what the other rows leave: the heading, the buttons, the warning, two notes,
    // and a question while it is asked.
    rows = (5 + (drumAsking?1:0) + (drumView.deleteAsking?1:0));
    listH = (height - ((float)rows * (ROW_H + 4)) - 12);
    if( listH < (4 * LIB_ROW_H) )
    {
        listH = (4 * LIB_ROW_H);
    }

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_labelf(ctxP, NK_TEXT_LEFT, "Drum images in %s and in the index", drumsDir);

    nk_layout_row(ctxP, NK_DYNAMIC, listH, 2, splitRatios);
    if( nk_group_begin(ctxP, "drumside", NK_WINDOW_NO_SCROLLBAR) )
    {
        if( drawLibraryList(ctxP, &drumView, "drumrows", (listH - 10)) )
        {
            refreshDrumHolds();
        }
        nk_group_end(ctxP);
    }
    if( nk_group_begin(ctxP, "drumholds", NK_WINDOW_BORDER) )
    {
        // Short of the panel's width: this panel's width is whole, its left edge is not, so a
        // full-width row ties with it and float rounding draws a horizontal bar at some widths.
        nk_layout_row(ctxP, NK_DYNAMIC, 18, 1, holdsRatios);
        if( !drumHoldsPath[0] )
        {
            nk_label(ctxP, "Choose an image to see what it holds.", NK_TEXT_LEFT);
        }
        for( lineP = drumHolds; drumHoldsPath[0] && *lineP; lineP = (nlP?(nlP + 1):(lineP + strlen(lineP))) )
        {
            nlP = strchr(lineP, '\n');
            nk_text(ctxP, lineP, (nlP?(int)(nlP - lineP):(int)strlen(lineP)), NK_TEXT_LEFT);
        }
        nk_group_end(ctxP);
    }

    if( drumAsking )
    {
        nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, askRatios);
        nk_label_colored(ctxP, "Save the current drum to the library first?", NK_TEXT_LEFT, styleColors[STYLE_WARNING]);
        if( button(ctxP, "Save as...", idle) )
        {
            drumAsking = false;
            drumPickAfterSave = true;
            startDialog(JOB_ASK_DRUMSAVE);
        }
        if( button(ctxP, "Don't save", idle) )
        {
            drumAsking = false;
            putDrum();
        }
        if( button(ctxP, "Cancel", idle) )
        {
            drumAsking = false;
            appLog("pick canceled; %s still holds the drum as it was", drumBakPath);
        }
    }
    drawDeleteQuestion(ctxP, &drumView, idle);

    nk_layout_row_dynamic(ctxP, ROW_H, 5);
    if( button(ctxP, "Pick", (canAct && entryP && (entryP->kind == LIB_IMAGE))) )
    {
        pickDrum(entryP->pathP);
    }
    if( button(ctxP, "Save drum...", (canAct && haveDrum)) )
    {
        drumPickAfterSave = false;
        startDialog(JOB_ASK_DRUMSAVE);
    }
    drawLibraryButtons(ctxP, &drumView, canAct);

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    if( pdp1Count > 0 )
    {
        nk_label_colored(ctxP, "pidp1 is running: a program writing the drum during Save drum can "
            "corrupt the save.", NK_TEXT_LEFT, styleColors[STYLE_WARNING]);
    }
    else
    {
        nk_label(ctxP, (haveDrum?"":"There is no drum file yet. Pick one to set one. "
            "Save drum has nothing to save."),
            NK_TEXT_LEFT);
    }
    if( (currentP = currentDrumFile(current)) )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "The drum image: drumfile=%s, copied back to it at a stop.", currentP);
    }
    else
    {
        nk_label(ctxP, "No drumfile: pdp23drum is the drum, and Pick keeps it in pdp23drum.bak.", NK_TEXT_LEFT);
    }
    nk_label(ctxP, "Fast load with overlays writes its tracks onto the drum: Pick first, then load.", NK_TEXT_LEFT);
}

// The Disks tab's dump panel, listH high in place of the lists: what was dumped and Close, then
// dsk1301's output, scrolling (owner, S1).
static void
drawDumpPanel(struct nk_context *ctxP, float listH)
{
static const float headRatios[] = { 0.83f, 0.16f };
static const float lineRatios[] = { 0.99f };
char shown[PATH_MAX + 64];
const char *lineP, *nlP;

    nk_layout_row_dynamic(ctxP, listH, 1);
    if( !nk_group_begin(ctxP, "dumpside", NK_WINDOW_NO_SCROLLBAR) )
    {
        return;
    }

    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 2, headRatios);
    fitTail(ctxP, dumpTitle, nk_widget_bounds(ctxP).w, shown, sizeof(shown));
    nk_label(ctxP, shown, NK_TEXT_LEFT);
    if( nk_button_label(ctxP, "Close") )
    {
        dumpOpen = false;
    }

    nk_layout_row_dynamic(ctxP, (listH - ROW_H - 14), 1);
    if( dumpScrollTop )
    {
        nk_group_set_scroll(ctxP, "dumplines", 0, 0);
        dumpScrollTop = false;
    }
    if( nk_group_begin(ctxP, "dumplines", NK_WINDOW_BORDER) )
    {
        // Short of the panel's width, as the Drums tab's column: a full-width row ties with it.
        nk_layout_row(ctxP, NK_DYNAMIC, 18, 1, lineRatios);
        for( lineP = dumpText; *lineP; lineP = (nlP?(nlP + 1):(lineP + strlen(lineP))) )
        {
            nlP = strchr(lineP, '\n');
            nk_text(ctxP, lineP, (nlP?(int)(nlP - lineP):(int)strlen(lineP)), NK_TEXT_LEFT);
        }
        nk_group_end(ctxP);
    }
    nk_group_end(ctxP);
}

// The Disks tab's dump row: the cylinder and the track, which tracks the cylinder holds, and Dump
// image and Dump module, which run dsk1301 dump on the chosen image or module (owner, S2).
static void
drawDumpRow(struct nk_context *ctxP, const LibEntry *entryP, const char *moduleFileP, bool canAct)
{
static const float dumpRatios[] = { 0.09f, 0.07f, 0.06f, 0.07f, 0.29f, 0.20f, 0.20f };
char what[32];
int cyl;

    cyl = dumpCylinder();
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 7, dumpRatios);
    nk_label(ctxP, "Cylinder", NK_TEXT_RIGHT);
    nk_edit_string_zero_terminated(ctxP, NK_EDIT_FIELD, dumpCyl, sizeof(dumpCyl), nk_filter_decimal);
    nk_label(ctxP, "Track", NK_TEXT_RIGHT);
    nk_edit_string_zero_terminated(ctxP, NK_EDIT_FIELD, dumpTrack, 5, nk_filter_decimal);
    if( cyl >= 0 )
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "tracks %d-%d, or none", (cyl * DISK_HEADS), ((cyl * DISK_HEADS) + DISK_HEADS - 1));
    }
    else
    {
        nk_labelf(ctxP, NK_TEXT_LEFT, "cylinder 0-%d", (DISK_CYLINDERS - 1));
    }
    if( button(ctxP, "Dump image", (canAct && (cyl >= 0) && entryP && (entryP->kind == LIB_IMAGE))) )
    {
        runDump(entryP->pathP, entryP->pathP, cyl);
    }
    if( button(ctxP, "Dump module", (canAct && (cyl >= 0) && moduleFileP)) )
    {
        snprintf(what, sizeof(what), "module %d", moduleChosen);
        runDump(moduleFileP, what, cyl);
    }
}

// The Disks tab's two lists, listH high: the library, and the count modules, their files from
// patternP, each with its file's time, "not made yet" or "not an image".
static void
drawDiskLists(struct nk_context *ctxP, float listH, const char *patternP, int count)
{
static const float splitRatios[] = { 0.62f, 0.38f };
static const float moduleRatios[] = { 0.99f };
char file[PATH_MAX];
char text[PATH_MAX + 64];
char when[32];
struct stat st;
struct tm tmWhen;
nk_bool chosen;
int m;

    nk_layout_row(ctxP, NK_DYNAMIC, listH, 2, splitRatios);
    if( nk_group_begin(ctxP, "diskside", NK_WINDOW_NO_SCROLLBAR) )
    {
        drawLibraryList(ctxP, &diskView, "diskrows", (listH - 10));
        nk_group_end(ctxP);
    }
    if( nk_group_begin(ctxP, "diskmodules", NK_WINDOW_BORDER) )
    {
        // Short of the panel's width, as the Drums tab's column: a full-width row ties with it.
        nk_layout_row(ctxP, NK_DYNAMIC, LIB_ROW_H, 1, moduleRatios);
        nk_label(ctxP, "Module the buttons act on:", NK_TEXT_LEFT);
        for( m = 0; m < count; m++ )
        {
            if( !diskModulePath(patternP, m, file) )
            {
                snprintf(text, sizeof(text), "%d  (its file name is too long)", m);
            }
            else if( stat(file, &st) )
            {
                snprintf(text, sizeof(text), "%d  %s  not made yet", m, baseName(file));
            }
            else if( st.st_size != DISK_IMAGE_SIZE )
            {
                snprintf(text, sizeof(text), "%d  %s  not an image", m, baseName(file));
            }
            else
            {
                localtime_r(&st.st_mtime, &tmWhen);
                strftime(when, sizeof(when), "%d-%b %H:%M", &tmWhen);
                snprintf(text, sizeof(text), "%d  %s  %s", m, baseName(file), when);
            }

            chosen = (m == moduleChosen);
            if( nk_selectable_label(ctxP, text, NK_TEXT_LEFT, &chosen) && chosen && !diskAsking )
            {
                moduleChosen = m;
            }
        }
        nk_group_end(ctxP);
    }
}

// The Disks tab: Disk/ and its index.txt, the disk's modules as pidp1.config sets them, Pick and
// Save module, which copy images, and the dump, the one program it runs (owner, S2).
static void
drawDisks(struct nk_context *ctxP, float height)
{
static const float askRatios[] = { 0.55f, 0.15f, 0.15f, 0.15f };
char pattern[PATH_MAX];
char moduleFile[PATH_MAX];
const LibEntry *entryP;
float listH;
bool idle, canAct, haveFile;
int rows, count;

    idle = ((job == JOB_NONE) && (queueCount == 0));
    canAct = (idle && !diskAsking && !diskView.deleteAsking);  // a question is answered before anything else is done
    entryP = selectedEntry(&diskView);
    count = diskModuleCount(pattern);
    if( moduleChosen >= count )
    {
        moduleChosen = 0;
    }
    haveFile = (diskModulePath(pattern, moduleChosen, moduleFile) && !access(moduleFile, F_OK));

    // The lists, or the dump, get what the other rows leave: the heading, the buttons, the dump
    // row, two notes, and a question while it is asked.
    rows = (5 + (diskAsking?1:0) + (diskView.deleteAsking?1:0));
    listH = (height - ((float)rows * (ROW_H + 4)) - 12);
    if( listH < (4 * LIB_ROW_H) )
    {
        listH = (4 * LIB_ROW_H);
    }

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_labelf(ctxP, NK_TEXT_LEFT, "Disk images in %s and in the index", diskLibDir);

    if( dumpOpen )
    {
        drawDumpPanel(ctxP, listH);
    }
    else
    {
        drawDiskLists(ctxP, listH, pattern, count);
    }

    if( diskAsking )
    {
        nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, askRatios);
        nk_labelf_colored(ctxP, NK_TEXT_LEFT, styleColors[STYLE_WARNING], "Save module %d to the library first?",
            diskPickModule);
        if( button(ctxP, "Save as...", idle) )
        {
            diskAsking = false;
            diskPickAfterSave = true;
            diskSaveModule = diskPickModule;
            startDialog(JOB_ASK_DISKSAVE);
        }
        if( button(ctxP, "Don't save", idle) )
        {
            diskAsking = false;
            putModule();
        }
        if( button(ctxP, "Cancel", idle) )
        {
            diskAsking = false;
            appLog("pick canceled; module %d is unchanged, and also in its .bak", diskPickModule);
        }
    }
    drawDeleteQuestion(ctxP, &diskView, idle);

    nk_layout_row_dynamic(ctxP, ROW_H, 5);
    if( button(ctxP, "Pick", (canAct && entryP && (entryP->kind == LIB_IMAGE))) )
    {
        pickModule(entryP->pathP);
    }
    if( button(ctxP, "Save module...", (canAct && haveFile)) )
    {
        diskPickAfterSave = false;
        diskSaveModule = moduleChosen;
        startDialog(JOB_ASK_DISKSAVE);
    }
    drawLibraryButtons(ctxP, &diskView, canAct);
    entryP = selectedEntry(&diskView);      // Delete entry may have taken it out
    drawDumpRow(ctxP, entryP, (haveFile?moduleFile:NULL), canAct);

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    if( pdp1Count > 0 )
    {
        nk_label_colored(ctxP, "pidp1 is running: halt the PDP-1 before Pick or Save module, or a disk "
            "transfer can mix.", NK_TEXT_LEFT, styleColors[STYLE_WARNING]);
    }
    else
    {
        nk_label(ctxP, "", NK_TEXT_LEFT);
    }
    nk_labelf(ctxP, NK_TEXT_LEFT, "Modules 0-%d, files %s; Pick keeps the module in its .bak.", (count - 1),
        pattern);
}

// The Microtape tab: drives 1-8 as microtapes.txt lists them, each with its write lock, Mount...,
// Mount selected and Unmount, then the tape library. mtp makes every change, and the table is
// read back from the file, so a change made in a terminal shows here too.
static void
drawMicrotape(struct nk_context *ctxP)
{
static const float rowRatios[] = { 0.08f, 0.38f, 0.14f, 0.12f, 0.16f, 0.12f };
char text[MT_SPEC_MAX + 32];
char shown[MT_SPEC_MAX + 32];
char name[PATH_MAX];
const LibEntry *entryP;
struct nk_rect bounds, region;
float listH;
nk_bool lock;
bool idle, known, has;
int d;

    idle = ((job == JOB_NONE) && (queueCount == 0));
    known = (mtList.error == 0);
    entryP = selectedEntry(&tapeView);
    region = nk_window_get_content_region(ctxP);

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_labelf(ctxP, NK_TEXT_LEFT, "Microtape drives, as %s lists them", mtListPath);
    for( d = 1; d <= MT_DRIVES; d++ )
    {
        has = (mtList.spec[d][0] != '\0');
        nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 6, rowRatios);
        nk_labelf(ctxP, NK_TEXT_LEFT, "Drive %d", d);

        if( !known )
        {
            snprintf(text, sizeof(text), "not known");
        }
        else if( !has )
        {
            snprintf(text, sizeof(text), "empty");
        }
        else if( !mtList.path[d][0] )
        {
            snprintf(text, sizeof(text), "bad entry, not mounted: %s", mtList.spec[d]);
        }
        else
        {
            snprintf(text, sizeof(text), "%s", mtList.path[d]);
        }
        bounds = nk_widget_bounds(ctxP);
        fitTail(ctxP, text, bounds.w, shown, sizeof(shown));
        nk_label(ctxP, shown, NK_TEXT_LEFT);
        if( strcmp(shown, text) && nk_input_is_mouse_hovering_rect(&ctxP->input, bounds) )
        {
            nk_tooltip(ctxP, text);
        }

        // The drive's WRITE LOCK switch. On a mounted drive a click mounts the same file again
        // with the lock flipped; on an empty one it is what the next mount uses.
        lock = microtapeLock(d);
        if( !(idle && known && (!has || mtList.path[d][0])) )
        {
            styleDisableBegin(ctxP);
            nk_checkbox_label(ctxP, "write lock", &lock);
            styleDisableEnd(ctxP);
        }
        else if( nk_checkbox_label(ctxP, "write lock", &lock) )
        {
            if( has )
            {
                remountMicrotape(d, lock);
            }
            else
            {
                mtLockNext[d] = lock;
            }
        }

        if( button(ctxP, "Mount...", (idle && known)) )
        {
            mtAskDrive = d;
            startDialog(JOB_ASK_MICROTAPE);
        }
        if( button(ctxP, "Mount selected", (idle && known && entryP && (entryP->kind == LIB_IMAGE))) )
        {
            tapeMtpName(entryP->pathP, name);
            mountMicrotape(d, name, microtapeLock(d), true);
        }
        if( button(ctxP, "Unmount", (idle && known && has)) )
        {
            unmountMicrotape(d);
        }
    }

    nk_layout_row_dynamic(ctxP, 12, 1);
    nk_spacing(ctxP, 1);
    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    if( !known )
    {
        nk_labelf_colored(ctxP, NK_TEXT_LEFT, styleColors[STYLE_WARNING], "microtapes.txt could not be listed: %s",
            strerror(mtList.error));
    }
    if( mtList.skipped > 0 )
    {
        nk_labelf_colored(ctxP, NK_TEXT_LEFT, styleColors[STYLE_WARNING],
            "%d line%s skipped: not \"<drive 1-8> <path>[,locked]\"", mtList.skipped, ((mtList.skipped == 1)?"":"s"));
    }
    nk_label(ctxP, "The emulator mounts a change at its next mse; a write lock change also rewinds the tape.",
        NK_TEXT_LEFT);
    nk_label(ctxP, "A tape a program mounts itself (mmt) is not shown.", NK_TEXT_LEFT);

    // The library takes what is left, above its row of buttons.
    nk_labelf(ctxP, NK_TEXT_LEFT, "Tape library: %s, then what its index lists; choose one, then Mount selected",
        microtapeDir);
    listH = ((region.y + region.h) - nk_widget_bounds(ctxP).y - (ROW_H + 12) -
        (tapeView.deleteAsking?(ROW_H + 4):0));
    if( listH < (3 * LIB_ROW_H) )
    {
        listH = (3 * LIB_ROW_H);
    }
    drawLibraryList(ctxP, &tapeView, "taperows", listH);
    drawDeleteQuestion(ctxP, &tapeView, idle);
    nk_layout_row_dynamic(ctxP, ROW_H, 3);
    drawLibraryButtons(ctxP, &tapeView, (idle && !tapeView.deleteAsking));
}

// A label that fits its cell, cut at the front with "...", and whole in a tooltip when cut.
static void
fittedLabel(struct nk_context *ctxP, const char *textP)
{
char shown[256];
struct nk_rect bounds;

    bounds = nk_widget_bounds(ctxP);
    fitTail(ctxP, textP, bounds.w, shown, sizeof(shown));
    nk_label(ctxP, shown, NK_TEXT_LEFT);
    if( strcmp(shown, textP) && nk_input_is_mouse_hovering_rect(&ctxP->input, bounds) )
    {
        nk_tooltip(ctxP, textP);
    }
}

// The Live tab: the emulator's sound and multiply and divide, changed at once and kept until the
// next reload. Every audio command applies the live audio flag, so with audio enabled any of
// these clicks starts the sound (owner, R1 of TASK-LIVE-AUDIO.md); none is sent without a click.
static void
drawLive(struct nk_context *ctxP)
{
static const float headRatios[] = { 0.25f, 0.25f, 0.25f, 0.25f };
static const float rowRatios[] = { 0.25f, 0.15f, 0.10f, 0.50f };    // a label, a field, Set, the reply
static const float footRatios[] = { 0.25f, 0.25f, 0.50f };
char reply[512];
char before[CONF_MAX_VALUE + 1];
nk_flags flags;
bool up;
int i;

    up = (portUp && (pdp1Count > 0) && !audioRestoring());

    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_label(ctxP, "Live settings: they take effect immediately, the next reload puts back pidp1.config's",
        NK_TEXT_LEFT);

    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, headRatios);
    nk_label(ctxP, "Audio", NK_TEXT_LEFT);
    audioLamp(ctxP);
    audioButton(ctxP);
    if( button(ctxP, "Read current values", up) )
    {
        liveReadValues();
    }

    // A row per value: Enter in the field or Set sends it.
    for( i = 0; i < LIVE_COUNT; i++ )
    {
        if( liveFileRow[i] && (i != liveActive) )
        {
            liveFromFile(i);    // follows pidp1.config until it is typed in
        }

        nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, rowRatios);
        nk_label(ctxP, liveValues[i].labelP, NK_TEXT_LEFT);
        snprintf(before, sizeof(before), "%.*s", CONF_MAX_VALUE, liveText[i]);
        flags = nk_edit_string_zero_terminated(ctxP, (NK_EDIT_FIELD | NK_EDIT_SIG_ENTER), liveText[i],
            sizeof(liveText[i]), ((i == LIVE_RATE)?nk_filter_decimal:nk_filter_float));
        if( flags & NK_EDIT_ACTIVE )
        {
            liveActive = i;
        }
        else if( liveActive == i )
        {
            liveActive = -1;
        }
        if( strcmp(before, liveText[i]) )
        {
            liveFileRow[i] = false;     // typed in, so no longer the file's
        }
        if( (button(ctxP, "Set", up) || (up && (flags & NK_EDIT_COMMITED))) )
        {
            liveSetValue(i);
        }
        fittedLabel(ctxP, liveNote[i]);
    }

    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, footRatios);
    if( button(ctxP, "CHM filters", up) )
    {
        liveChmFilters();
    }
    if( button(ctxP, "Overflows", up) )
    {
        liveCommand("audio overflow", overflowNote, sizeof(overflowNote), reply, sizeof(reply));
    }
    fittedLabel(ctxP, overflowNote);

    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 3, footRatios);
    if( button(ctxP, "Save to pidp1.config", liveAnySet()) )
    {
        liveSave();
    }
    nk_label(ctxP, "", NK_TEXT_LEFT);
    nk_label(ctxP, (liveAnySet()?"writes the values set here with no reload":"nothing set here yet"), NK_TEXT_LEFT);

    // Multiply and divide, read every MULDIV_POLL_MS while this tab is shown (pollMuldiv).
    nk_layout_row_dynamic(ctxP, 12, 1);
    nk_spacing(ctxP, 1);
    nk_layout_row(ctxP, NK_DYNAMIC, ROW_H, 4, headRatios);
    nk_label(ctxP, "Multiply and divide", NK_TEXT_LEFT);
    if( pdp1Count == 0 )
    {
        indicator(ctxP, "pidp1 not running", false);
    }
    else if( !portUp )
    {
        indicator(ctxP, "pidp1 not answering", false);
    }
    else
    {
        indicator(ctxP, ((muldivState == 1)?"is on":((muldivState == 0)?"is off":"not known yet")),
            (muldivState == 1));
    }
    if( button(ctxP, ((muldivState == 1)?"Turn off":"Turn on"), (portUp && (pdp1Count > 0) && (muldivState >= 0))) )
    {
        muldivSet(muldivState != 1);
    }
    nk_label(ctxP, "", NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctxP, ROW_H, 1);
    nk_label(ctxP, "Until the next reload, the CPU tab's muldiv setting is the saved value.", NK_TEXT_LEFT);
}

// Draw the current tab's rows in the height left, and remember what they took. The rows' last
// spacing is not counted, or a tab that fits would get a bar for it.
static void
drawTab(struct nk_context *ctxP, float height)
{
float top;

    top = nk_widget_bounds(ctxP).y;
    if( tab == TAB_CONTROL )
    {
        drawControl(ctxP);
    }
    else if( tab == TAB_LIVE )
    {
        drawLive(ctxP);
    }
    else if( tab == TAB_MICROTAPE )
    {
        drawMicrotape(ctxP);
    }
    else if( tab == TAB_DRUMS )
    {
        drawDrums(ctxP, height);
    }
    else if( tab == TAB_DISKS )
    {
        drawDisks(ctxP, height);
    }
    else if( tab == TAB_SETTINGS )
    {
        drawSettings(ctxP, height);
    }
    else
    {
        drawLog(ctxP, height);
    }
    tabHeight[tab] = (nk_widget_bounds(ctxP).y - top - ctxP->style.window.spacing.y);
}

// True when the current tab takes more than the height left. Settings and Log are made to fill
// what they are given, and scroll in their own lists.
static bool
tabScrolls(float height)
{
    return( (tab != TAB_SETTINGS) && (tab != TAB_LOG) && (tabHeight[tab] > height) );
}

// Draw the whole window for one frame. The main window never scrolls, so the indicator, the buttons
// and the tabs stay in view. A tab that fits is drawn straight in it; one that does not is drawn
// in a group with a bar. Each tab has a group name of its own, unlike any list's in the tabs,
// because Nuklear keeps the scroll offset by name and a shared name shares the offset.
static void
drawFrame(struct nk_context *ctxP, int width, int height)
{
static const char *const groupNames[TAB_COUNT] = { "tabcontrol", "tablive", "tabmicrotape", "tabdrums", "tabdisks",
    "", "" };
struct nk_rect region;
float left;
bool scrolls;

    if( nk_begin(ctxP, "pdp1central", nk_rect(0, 0, width, height), NK_WINDOW_NO_SCROLLBAR) )
    {
        drawStatus(ctxP);

        nk_layout_row_dynamic(ctxP, ROW_H, TAB_COUNT);
        if( nk_select_label(ctxP, "Control", NK_TEXT_CENTERED, (tab == TAB_CONTROL)) )
        {
            tab = TAB_CONTROL;
        }
        if( nk_select_label(ctxP, "Live", NK_TEXT_CENTERED, (tab == TAB_LIVE)) )
        {
            tab = TAB_LIVE;
        }
        if( nk_select_label(ctxP, "Microtape", NK_TEXT_CENTERED, (tab == TAB_MICROTAPE)) && (tab != TAB_MICROTAPE) )
        {
            tab = TAB_MICROTAPE;
            statusMs = 0;       // list its library at once
        }
        if( nk_select_label(ctxP, "Drums", NK_TEXT_CENTERED, (tab == TAB_DRUMS)) && (tab != TAB_DRUMS) )
        {
            tab = TAB_DRUMS;
            statusMs = 0;
        }
        if( nk_select_label(ctxP, "Disks", NK_TEXT_CENTERED, (tab == TAB_DISKS)) && (tab != TAB_DISKS) )
        {
            tab = TAB_DISKS;
            statusMs = 0;
        }
        if( nk_select_label(ctxP, "Settings", NK_TEXT_CENTERED, (tab == TAB_SETTINGS)) )
        {
            tab = TAB_SETTINGS;
        }
        if( nk_select_label(ctxP, "Log", NK_TEXT_CENTERED, (tab == TAB_LOG)) )
        {
            tab = TAB_LOG;
        }

        region = nk_window_get_content_region(ctxP);
        left = (region.h - (nk_widget_bounds(ctxP).y - region.y));
        scrolls = tabScrolls(left);
        if( !scrolls )
        {
            drawTab(ctxP, left);
        }
        else
        {
            nk_layout_row_dynamic(ctxP, left, 1);
            if( nk_group_begin(ctxP, groupNames[tab], 0) )
            {
                drawTab(ctxP, left);
                nk_group_end(ctxP);
            }
        }
        redrawNow = (scrolls != tabScrolls(left));
    }
    nk_end(ctxP);
}

// Where the window opens and how high. On a screen it fits, as it always did. On a shorter one
// it takes the usable height, less room for its title bar, and opens at the top of that area:
// centered on the whole screen, its title bar would be under the desktop's menu bar.
static void
fitWindow(int *yP, int *heightP)
{
SDL_Rect usable;

    *yP = SDL_WINDOWPOS_CENTERED;
    *heightP = WINDOW_H;
    if( !SDL_GetDisplayUsableBounds(0, &usable) && (usable.h > TITLE_MARGIN) &&
        ((WINDOW_H + TITLE_MARGIN) > usable.h) )
    {
        *yP = (usable.y + TITLE_MARGIN);
        *heightP = (usable.h - TITLE_MARGIN);
    }
}

// Move the window while the right button is held, as t30dpy does: a window that opens with its
// title bar off a small screen, or under the desktop's menu bar, can still be moved. Screen
// coordinates throughout, so the window moving under the cursor does not feed back into the
// distance. Wayland does not let a program place its own window; under XWayland, where SDL2
// runs by default, it works. pdp1central's widgets do not use the right button.
static void
dragWindow(SDL_Window *windowP, const SDL_Event *eventP)
{
static bool dragging;
static int startX, startY;      // the cursor on the screen when the button went down
static int windowX, windowY;    // the window on the screen then
int x, y;

    if( (eventP->type == SDL_MOUSEBUTTONDOWN) && (eventP->button.button == SDL_BUTTON_RIGHT) )
    {
        dragging = true;
        SDL_GetGlobalMouseState(&startX, &startY);
        SDL_GetWindowPosition(windowP, &windowX, &windowY);
    }
    else if( (eventP->type == SDL_MOUSEBUTTONUP) && (eventP->button.button == SDL_BUTTON_RIGHT) )
    {
        dragging = false;
    }
    else if( (eventP->type == SDL_MOUSEMOTION) && dragging )
    {
        SDL_GetGlobalMouseState(&x, &y);
        SDL_SetWindowPosition(windowP, (windowX + (x - startX)), (windowY + (y - startY)));
    }
}

// Set every path from the root, and the schema's default location.
// Returns false if the root is too long for them.
static bool
setPaths(const char *rootP, const char *schemaArgP)
{
bool ok;

    if( strlen(rootP) >= (PATH_MAX - 64) )
    {
        return(false);
    }

    strcpy(rootPath, rootP);
    ok = (rootJoin(configPath, "pidp1.config") &&
        rootJoin(examplePath, "pidp1.config.example") &&
        rootJoin(controlPath, "pdp1control.config") &&
        rootJoin(scriptPath, "bin/pdp1control.sh") &&
        rootJoin(askPath, "bin/askfile") &&
        rootJoin(fastloadPath, "bin/fastload") &&
        rootJoin(ovlloadPath, "bin/ovlload") &&
        rootJoin(drumPath, "pdp23drum") &&
        rootJoin(drumBakPath, "pdp23drum.bak") &&
        rootJoin(drumsDir, "Drums") &&
        rootJoin(drumlistPath, "bin/drumlist") &&
        rootJoin(diskLibDir, "Disk") &&
        rootJoin(moduleDefault, "ibm1301m%d") &&
        rootJoin(dsk1301Path, "bin/dsk1301") &&
        rootJoin(savePunchPath, "bin/save_ptp.sh") &&
        rootJoin(mtpPath, "bin/mtp") &&
        rootJoin(t30dpyPath, "bin/t30dpy") &&
        rootJoin(mtListPath, "microtapes.txt") &&
        rootJoin(microtapeDir, "Microtapes") &&
        rootJoin(tapesDir, "tapes") &&
        rootJoin(fontPath, "src/pdp1_periph/DejaVuSansMono.ttf") &&
        rootJoin(stylePath, "pdp1central.config"));
    if( schemaArgP )
    {
        ok = ok && (snprintf(schemaPath, sizeof(schemaPath), "%s", schemaArgP) < (int)sizeof(schemaPath));
    }
    else
    {
        ok = ok && rootJoin(schemaPath, "src/pdp1central/pidp1config.schema");
    }

    return(ok);
}

int
main(int argc, char **argv)
{
struct nk_context *ctxP;
struct nk_font_atlas *atlasP;
struct nk_font *fontP;
SDL_Window *windowP;
SDL_Renderer *rendererP;
SDL_Event event;
const char *rootArgP, *schemaArgP;
char error[512];
struct stat st;
int opt, width, height, y;
unsigned actionSeq;     // statusSeq when the current click or key press began
bool actionEnded;       // a click or key press ended in this frame

    rootArgP = DEFAULT_ROOT;
    schemaArgP = NULL;
    while( (opt = getopt(argc, argv, "r:s:")) != -1 )
    {
        if( opt == 'r' )
        {
            rootArgP = optarg;
        }
        else if( opt == 's' )
        {
            schemaArgP = optarg;
        }
        else
        {
            fprintf(stderr, "usage: pdp1central [-r root] [-s schema]\n");
            return(1);
        }
    }

    if( !setPaths(rootArgP, schemaArgP) )
    {
        fprintf(stderr, "pdp1central: the root or schema path is too long\n");
        return(1);
    }

    // The script and the dialogs find the same root through PIDP1_ROOT.
    if( strcmp(rootPath, DEFAULT_ROOT) )
    {
        setenv("PIDP1_ROOT", rootPath, 1);
    }

    if( !(schemaP = schemaLoad(schemaPath, error, sizeof(error))) )
    {
        fprintf(stderr, "pdp1central: %s\n", error);
        return(1);
    }

    loadConfig();
    if( !diskCfP )
    {
        fprintf(stderr, "pdp1central: cannot read %s\n", configPath);
        return(1);
    }
    controlCfP = confLoad(controlPath);
    liveForget();               // the Live tab's fields start from the file
    if( !libInit(&tapeView.lib, microtapeDir, ".mtp") || !libInit(&drumView.lib, drumsDir, ".drm") ||
        !libInit(&diskView.lib, diskLibDir, ".dsk") )
    {
        fprintf(stderr, "pdp1central: out of memory\n");
        return(1);
    }

    if( SDL_Init(SDL_INIT_VIDEO) )
    {
        fprintf(stderr, "pdp1central: SDL_Init: %s\n", SDL_GetError());
        return(1);
    }

    fitWindow(&y, &height);
    if( !(windowP = SDL_CreateWindow("pdp1central", SDL_WINDOWPOS_CENTERED, y, WINDOW_W, height,
        (SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE))) )
    {
        fprintf(stderr, "pdp1central: SDL_CreateWindow: %s\n", SDL_GetError());
        return(1);
    }

    if( !(rendererP = SDL_CreateRenderer(windowP, -1, (SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC))) &&
        !(rendererP = SDL_CreateRenderer(windowP, -1, SDL_RENDERER_SOFTWARE)) )
    {
        fprintf(stderr, "pdp1central: SDL_CreateRenderer: %s\n", SDL_GetError());
        return(1);
    }

    // The font the peripherals window uses, or Nuklear's own when it is not there.
    ctxP = nk_sdl_init(windowP, rendererP);
    nk_sdl_font_stash_begin(&atlasP);
    fontP = (!stat(fontPath, &st)?nk_font_atlas_add_from_file(atlasP, fontPath, 16, NULL):NULL);
    if( !fontP )
    {
        fontP = nk_font_atlas_add_default(atlasP, 15, NULL);
    }
    nk_sdl_font_stash_end();
    nk_style_set_font(ctxP, &fontP->handle);

    styleUse(ctxP, STYLE_DEFAULT);

    appLog("pdp1central started; root %s", rootPath);
    loadStyle(ctxP);
    exitNow = false;
    actionSeq = statusSeq;
    while( !exitNow )
    {
        nk_input_begin(ctxP);
        actionEnded = false;
        if( SDL_WaitEventTimeout(&event, (redrawNow?0:250)) )
        {
            do
            {
                if( event.type == SDL_QUIT )
                {
                    requestExit();
                }
                // Nuklear acts on the press, so the count taken here lets the release keep an
                // error the press raised. Pointer moves and the wheel act on nothing.
                if( (event.type == SDL_MOUSEBUTTONDOWN) || (event.type == SDL_KEYDOWN) )
                {
                    actionSeq = statusSeq;
                }
                if( (event.type == SDL_MOUSEBUTTONUP) || (event.type == SDL_KEYDOWN) )
                {
                    actionEnded = true;
                }
                dragWindow(windowP, &event);
                nk_sdl_handle_event(&event);
                // Give the UI a frame to handle the press before a queued release.
                if( (event.type == SDL_MOUSEBUTTONDOWN) && (event.button.button == SDL_BUTTON_LEFT) )
                {
                    break;
                }
            } while( SDL_PollEvent(&event) );
        }
        nk_sdl_handle_grab();
        nk_input_end(ctxP);

        pollChild();
        if( exitPending && (job == JOB_NONE) && (queueCount == 0) )
        {
            exitNow = true;
        }
        if( (statusMs == 0) || ((SDL_GetTicks() - statusMs) >= 1000) )
        {
            refreshStatus(ctxP);
            statusMs = SDL_GetTicks();
        }
        pollAudio();
        pollMuldiv();
        pollRun();

        if( pendingScheme[0] )
        {
            setScheme(ctxP, pendingScheme);
            pendingScheme[0] = '\0';
        }

        SDL_GetWindowSize(windowP, &width, &height);
        drawFrame(ctxP, width, height);

        // The error goes once an action has ended with no newer error, after the frame that
        // handled it: clearing it before would move the rows below the strip up under the
        // pointer, and the click would land on the widget below the one aimed at.
        if( actionEnded && statusNote[0] && (statusSeq == actionSeq) )
        {
            statusNote[0] = '\0';
            redrawNow = true;
        }

        SDL_SetRenderDrawColor(rendererP, styleColors[NK_COLOR_WINDOW].r, styleColors[NK_COLOR_WINDOW].g,
            styleColors[NK_COLOR_WINDOW].b, 255);
        SDL_RenderClear(rendererP);
        nk_sdl_render(NK_ANTI_ALIASING_ON);
        SDL_RenderPresent(rendererP);
    }

    // The emulator and what the script started are in another session and carry on. A child
    // still running here was left by a second Exit, and ends at its next write to our pipe.
    nk_sdl_shutdown();
    SDL_DestroyRenderer(rendererP);
    SDL_DestroyWindow(windowP);
    SDL_Quit();
    return(0);
}
