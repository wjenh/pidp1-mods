/*
 * Implementation of the per-GPIO-pin API declared in gpiolib.h.
 * Locates every GPIO_CHIP_T linked into the binary via device-tree probing, builds a flat
 * GPIO-number space across however many chips are found, chip 0 at GPIO 0, chip 1 starting
 * at the next round-hundred boundary, etc., and dispatches every gpio_*() call to whichever
 * chip instance owns that GPIO number.
*/

#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "gpiochip.h"
#include "util.h"
#ifdef HAVE_GPIOD
#include "gpiolib_gpiod.h"
#endif

#define ARRAY_SIZE(_a) (sizeof(_a) / sizeof(_a[0]))

#define MAX_GPIO_CHIPS 8

// One probed-and-instantiated GPIO chip; which GPIO_CHIP_T it is, its device-tree node and
// physical register address, the /dev/gpiomemN fd (if any) used to map it, and the flat
// GPIO-number range [base, base+numGpios) it occupies in this process's GPIO space.
typedef struct GPIO_CHIP_INSTANCE_
{
    const GPIO_CHIP_T *chipP;
    const char *nameP;
    const char *dtnodeP;
    int memFd;
    void *privP;
    uint64_t physAddr;
    unsigned numGpios;
    uint32_t base;
} GPIO_CHIP_INSTANCE_T;

static unsigned numGpioChips;
static GPIO_CHIP_INSTANCE_T gpioChips[MAX_GPIO_CHIPS];

static unsigned numGpios;
static unsigned firstHdrPin = GPIO_INVALID;
static unsigned lastHdrPin = GPIO_INVALID;
static const char *gpioNames[MAX_GPIO_PINS];
static unsigned hdrGpios[NUM_HDR_PINS + 1];

const char *pull_names[] = { "pn", "pd", "pu", "--" };
const char *drive_names[] = { "dl", "dh", "--" };
const char *fsel_names[] =
{
    "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
    "a8", "??", "??", "??", "??", "??", "??", "??",
    "ip", "op", "gp", "no"
};

void (*verbose_callback)(const char *);

#ifdef HAVE_GPIOD
// On a kernel that ships no gpiomem and locks /dev/mem with
// CONFIG_STRICT_DEVMEM (Fedora's aarch64), the register backend cannot map
// anything. With the libgpiod backend active that is survivable - every
// operation the panel needs has a line-request equivalent - so the register
// path's failures stop being fatal. gpiolib_mmap() additionally drops the
// half-initialized chip table so gpioGetInterface() fails cleanly instead of
// handing out callbacks aimed at registers that were never mapped.
static int
gpiod_tolerate(int rc)
{
    if( (rc < 0) && gpiod_backend_active() )
    {
        return(0);
    }

    return(rc);
}

static int
gpiod_tolerate_mmap(int rc)
{
    if( rc && gpiod_backend_active() )
    {
        numGpioChips = 0;
        return(0);
    }

    return(rc);
}
#else
#define gpiod_tolerate(rc)         (rc)
#define gpiod_tolerate_mmap(rc)    (rc)
#endif

// Instantiates chip calling its gpio_create_instance() interface method with dtnodeP and
// records it in the gpioChips[] table at slot numGpioChips.
// Returns a pointer to the new slot, or NULL if the table is already full.
// MAX_GPIO_CHIPS should always be generous enough not to hit this on real hardware.
static GPIO_CHIP_INSTANCE_T *
gpioCreateInstance(const GPIO_CHIP_T *chipP, uint64_t physAddr, const char *nameP,
    const char *dtnodeP)
{
GPIO_CHIP_INSTANCE_T *instP;

    if( numGpioChips >= MAX_GPIO_CHIPS )
    {
        assert(0);
        return(NULL);
    }

    instP = &gpioChips[numGpioChips];

    instP->chipP = chipP;
    instP->nameP = nameP ? nameP : chipP->name;
    instP->dtnodeP = dtnodeP;
    instP->physAddr = physAddr;
    instP->privP = NULL;
    instP->base = 0;

    instP->privP = chipP->interface->gpio_create_instance(chipP, dtnodeP);
    if( !instP->privP )
    {
        return(NULL);
    }

    numGpioChips++;

    return(instP);
}

// Finds which probed chip instance owns GPIO number 'gpio' and resolves the interface/priv
// pointer plus per-chip offset a gpio_*() call needs to dispatch to it.
// Returns 0 and fills in *ifacePP/*privPP/*offsetP on success, -1 if 'gpio' is not owned by any probed chip.
// *ifacePP is left NULL in that case also.
static int
gpioGetInterface(unsigned gpio, const GPIO_CHIP_INTERFACE_T **ifacePP, void **privPP,
    unsigned *offsetP)
{
unsigned i;
GPIO_CHIP_INSTANCE_T *instP;
const GPIO_CHIP_T *chipP;

    *ifacePP = NULL;

    for( i = 0; i < numGpioChips; i++ )
    {
        instP = &gpioChips[i];
        chipP = instP->chipP;

        if( (gpio >= instP->base) && (gpio < (instP->base + instP->numGpios)) )
        {
            *ifacePP = chipP->interface;
            *privPP = instP->privP;
            *offsetP = gpio - instP->base;
            return(0);
        }
    }

    return(-1);
}

// See gpiolib.h.
int
gpio_num_is_valid(unsigned gpio)
{
#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        return(gpiod_backend_num_is_valid(gpio));
    }
#endif

    return( (gpio < MAX_GPIO_PINS) && !!gpioNames[gpio] );
}

// See gpiolib.h.
GPIO_DIR_T
gpio_get_dir(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        return(gpiod_backend_get_dir(gpio));
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        return( ifaceP->gpio_get_dir(privP, gpioOffset) );
    }

    return(DIR_MAX);
}

// See gpiolib.h.
void
gpio_set_dir(unsigned gpio, GPIO_DIR_T dir)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        gpiod_backend_set_dir(gpio, dir);
        return;
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        ifaceP->gpio_set_dir(privP, gpioOffset, dir);
    }
}

// See gpiolib.h.
GPIO_FSEL_T
gpio_get_fsel(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
GPIO_FSEL_T fsel;
unsigned gpioOffset;
void *privP;

    ifaceP = NULL;
    fsel = GPIO_FSEL_MAX;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        fsel = ifaceP->gpio_get_fsel(privP, gpioOffset);
    }

    if( fsel == GPIO_FSEL_GPIO )
    {
        if( gpio_get_dir(gpio) == DIR_OUTPUT )
        {
            fsel = GPIO_FSEL_OUTPUT;
        }
        else
        {
            fsel = GPIO_FSEL_INPUT;
        }
    }

    return(fsel);
}

// See gpiolib.h.
void
gpio_set_fsel(unsigned gpio, const GPIO_FSEL_T func)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    // Input/output is a direction, which the character device owns; anything
    // else is pin multiplexing, which it does not expose, and stays with the
    // register backend.
    if( gpiod_backend_active() &&
        ((func == GPIO_FSEL_INPUT) || (func == GPIO_FSEL_OUTPUT)) )
    {
        gpiod_backend_set_fsel(gpio, func);
        return;
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        ifaceP->gpio_set_fsel(privP, gpioOffset, func);
    }
}

// See gpiolib.h.
void
gpio_set_drive(unsigned gpio, GPIO_DRIVE_T drv)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        gpiod_backend_set_drive(gpio, drv);
        return;
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        ifaceP->gpio_set_drive(privP, gpioOffset, drv);
    }
}

// See gpiolib.h.
// Asserts if 'count' exceeds GPIO_MULTI_MAX_PINS.
void
gpio_set_multi_drive(const int *gpios, const GPIO_DRIVE_T *drvs, int count)
{
uint32_t chipGpios[MAX_GPIO_CHIPS][GPIO_MULTI_MAX_PINS];
GPIO_DRIVE_T chipDrvs[MAX_GPIO_CHIPS][GPIO_MULTI_MAX_PINS];
int chipCount[MAX_GPIO_CHIPS];
GPIO_CHIP_INSTANCE_T *instP;
unsigned gpio;
unsigned c;
int i;

    assert(count <= GPIO_MULTI_MAX_PINS);

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        gpiod_backend_set_multi_drive(gpios, drvs, count);
        return;
    }
#endif

    for(c = 0; c < numGpioChips; c++)
    {
        chipCount[c] = 0;
    }

    // Bucket each entry by which probed chip instance owns it  translating to that instance's
    // own zero-based GPIO numbering along the way.
    for(i = 0; i < count; i++)
    {
        gpio = (unsigned)gpios[i];

        for(c = 0; c < numGpioChips; c++)
        {
            instP = &gpioChips[c];

            if( (gpio >= instP->base) && (gpio < (instP->base + instP->numGpios)) )
            {
                chipGpios[c][chipCount[c]] = gpio - instP->base;
                chipDrvs[c][chipCount[c]] = drvs[i];
                chipCount[c]++;
                break;
            }
        }
    }

    // One batched call per chip instance actually touched.
    // An instance nothing landed on is skipped entirely,
    // so a single-chip batch, the common case, issues exactly one call.
    for(c = 0; c < numGpioChips; c++)
    {
        if( chipCount[c] )
        {
            instP = &gpioChips[c];
            instP->chipP->interface->gpio_set_multi_drive(instP->privP, chipGpios[c],
                chipDrvs[c], chipCount[c]);
        }
    }
}

// See gpiolib.h.
void
gpio_set(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        gpiod_backend_set(gpio);
        return;
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        ifaceP->gpio_set_drive(privP, gpioOffset, 1);
        ifaceP->gpio_set_dir(privP, gpioOffset, DIR_OUTPUT);
    }
}

// See gpiolib.h.
void
gpio_clear(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        gpiod_backend_clear(gpio);
        return;
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        ifaceP->gpio_set_drive(privP, gpioOffset, 0);
        ifaceP->gpio_set_dir(privP, gpioOffset, DIR_OUTPUT);
    }
}

// See gpiolib.h.
int
gpio_get_level(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        return(gpiod_backend_get_level(gpio));
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        return( ifaceP->gpio_get_level(privP, gpioOffset) );
    }

    return(0);
}

// See gpiolib.h.
GPIO_DRIVE_T
gpio_get_drive(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        return( ifaceP->gpio_get_drive(privP, gpioOffset) );
    }

    return(DRIVE_MAX);
}

// See gpiolib.h.
GPIO_PULL_T
gpio_get_pull(unsigned gpio)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        return(gpiod_backend_get_pull(gpio));
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        return( ifaceP->gpio_get_pull(privP, gpioOffset) );
    }

    return(PULL_MAX);
}

// See gpiolib.h.
void
gpio_set_pull(unsigned gpio, GPIO_PULL_T pull)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

#ifdef HAVE_GPIOD
    if( gpiod_backend_active() )
    {
        gpiod_backend_set_pull(gpio, pull);
        return;
    }
#endif

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        ifaceP->gpio_set_pull(privP, gpioOffset, pull);
    }
}

// See gpiolib.h.
void
gpio_get_pin_range(unsigned *first, unsigned *last)
{
unsigned i;
uint32_t base;

    if( firstHdrPin == GPIO_INVALID )
    {
        for( i = 0; i < numGpioChips; i++ )
        {
            if( !strncmp(gpioChips[i].nameP, "bcm2", 4) || !strcmp(gpioChips[i].nameP, "rp1") )
            {
                // Assume it's the standard RPi 40-pin header layout
                base = gpioChips[i].base;

                hdrGpios[3] = base + 2;
                hdrGpios[5] = base + 3;
                hdrGpios[7] = base + 4;
                hdrGpios[8] = base + 14;
                hdrGpios[10] = base + 15;
                hdrGpios[11] = base + 17;
                hdrGpios[12] = base + 18;
                hdrGpios[13] = base + 27;
                hdrGpios[15] = base + 22;
                hdrGpios[16] = base + 23;
                hdrGpios[18] = base + 24;
                hdrGpios[19] = base + 10;
                hdrGpios[21] = base + 9;
                hdrGpios[18] = base + 24;
                hdrGpios[22] = base + 25;
                hdrGpios[23] = base + 11;
                hdrGpios[24] = base + 8;
                hdrGpios[26] = base + 7;
                hdrGpios[27] = base + 0;
                hdrGpios[28] = base + 1;
                hdrGpios[29] = base + 5;
                hdrGpios[31] = base + 6;
                hdrGpios[32] = base + 12;
                hdrGpios[33] = base + 13;
                hdrGpios[35] = base + 19;
                hdrGpios[36] = base + 16;
                hdrGpios[37] = base + 26;
                hdrGpios[38] = base + 20;
                hdrGpios[40] = base + 21;

                firstHdrPin = 1;
                lastHdrPin = 40;
                break;
            }
        }
    }

    if( first )
    {
        *first = firstHdrPin;
    }

    if( last )
    {
        *last = lastHdrPin;
    }
}

// See gpiolib.h.
unsigned
gpio_for_pin(int pin)
{
    if( (pin >= 1) && (pin <= NUM_HDR_PINS) )
    {
        return(hdrGpios[pin]);
    }

    return(GPIO_INVALID);
}

// See gpiolib.h.
int
gpio_to_pin(unsigned gpio)
{
int i;

    for( i = 1; i <= NUM_HDR_PINS; i++ )
    {
        if( hdrGpios[i] == gpio )
        {
            return(i);
        }
    }

    return(-1);
}

// See gpiolib.h.
unsigned
gpio_get_gpio_by_name(const char *name, int name_len)
{
unsigned gpio;
const char *gpioNameP;
const char *pP;
int len;

    if( !name_len )
    {
        name_len = strlen(name);
    }

    for( gpio = 0; gpio < numGpios; gpio++ )
    {
        gpioNameP = gpioNames[gpio];
        if( !gpioNameP )
        {
            continue;
        }

        // A GPIO's recorded name can be a "primary/alias" pair.
        // Check each '/'-separated component in turn.
        for( pP = gpioNameP; *pP; )
        {
            len = strcspn(pP, "/");
            if( (len == name_len) && (memcmp(name, pP, name_len) == 0) )
            {
                return(gpio);
            }

            pP += len;
            if( *pP == '/' )
            {
                pP++;
            }
        }
    }

    return(GPIO_INVALID);
}

// See gpiolib.h.
const char *
gpio_get_name(unsigned gpio)
{
    if( gpio < numGpios )
    {
        return(gpioNames[gpio]);
    }

    switch( gpio )
    {
    case GPIO_INVALID:
        return("-");

    case GPIO_GND:
        return("gnd");

    case GPIO_5V:
        return("5v");

    case GPIO_3V3:
        return("3v3");

    case GPIO_1V8:
        return("1v8");

    case GPIO_OTHER:
    default:
        return("???");
    }
}

// See gpiolib.h.
const char *
gpio_get_gpio_fsel_name(unsigned gpio, GPIO_FSEL_T fsel)
{
const GPIO_CHIP_INTERFACE_T *ifaceP;
unsigned gpioOffset;
void *privP;

    ifaceP = NULL;

    if( gpioGetInterface(gpio, &ifaceP, &privP, &gpioOffset) == 0 )
    {
        return( ifaceP->gpio_get_fsel_name(privP, gpioOffset, fsel) );
    }

    return(NULL);
}

// See gpiolib.h.
const char *
gpio_get_fsel_name(GPIO_FSEL_T fsel)
{
    if( (unsigned)fsel < ARRAY_SIZE(fsel_names) )
    {
        return(fsel_names[fsel]);
    }

    return(NULL);
}

// See gpiolib.h.
const char *
gpio_get_pull_name(GPIO_PULL_T pull)
{
    if( (unsigned)pull < ARRAY_SIZE(pull_names) )
    {
        return(pull_names[pull]);
    }

    return(NULL);
}

// See gpiolib.h.
const char *
gpio_get_drive_name(GPIO_DRIVE_T drive)
{
    if( (unsigned)drive < ARRAY_SIZE(drive_names) )
    {
        return(drive_names[drive]);
    }

    return(NULL);
}

// Searches every GPIO_CHIP_T in the linker-provided "gpiochips" section
// for one whose "name" or "compatible" string matches 'name'.'
// Returns a pointer to the matching GPIO_CHIP_T, or NULL if 'name' is NULL or no chip matches.
static const GPIO_CHIP_T *
gpioFindChip(const char *name)
{
const GPIO_CHIP_T *chipP;

    for( chipP = &__start_gpiochips; name && (chipP < &__stop_gpiochips); chipP++ )
    {
        if( !strcmp(name, chipP->name) || !strcmp(name, chipP->compatible) )
        {
            return(chipP);
        }
    }

    return(NULL);
}

// See gpiolib.h.
// Returns the total number of GPIOs found across every probed chip, which
// may be 0 on a system with no recognized GPIO controller, or -1 if a chip was found but
// its address could not be resolved or its instance could not be created, or if the total
// GPIO count exceeds MAX_GPIO_PINS.
int
gpiolib_init(void)
{
const GPIO_CHIP_T *chipP;
GPIO_CHIP_INSTANCE_T *instP;
char pathBuf[FILENAME_MAX];
char gpiomemIdx[4];
const char *dtPath = "/proc/device-tree";
const char *pP;
char *aliasP, *namesP, *endP, *compatibleP;
uint64_t physAddr;
size_t namesLen;
unsigned gpioBase;
unsigned pin, i, gpio;
char nameBuf[32];
const char *nameP, *archNameP;

    aliasP = NULL;

#ifdef HAVE_GPIOD
    // Ask the kernel GPIO character device for the panel's chip. It claims
    // nothing unless the operator asked for this path (gpiod_backend_probe),
    // so by default everything below stays on the register backend exactly as
    // before; when a chip is claimed, its presence also makes the register
    // path's failures survivable, which is what a distribution kernel with
    // STRICT_DEVMEM needs (see gpiod_tolerate()). The device-tree probe runs
    // either way: it owns the header pin/name tables the caller prints.
    gpiod_backend_probe();
#endif

    for( pin = 0; pin <= NUM_HDR_PINS; pin++ )
    {
        hdrGpios[pin] = GPIO_INVALID;
    }

    // There is currently only one header layout
    hdrGpios[1] = GPIO_3V3;
    hdrGpios[17] = GPIO_3V3;
    hdrGpios[2] = GPIO_5V;
    hdrGpios[4] = GPIO_5V;
    hdrGpios[6] = GPIO_GND;
    hdrGpios[9] = GPIO_GND;
    hdrGpios[14] = GPIO_GND;
    hdrGpios[20] = GPIO_GND;
    hdrGpios[25] = GPIO_GND;
    hdrGpios[30] = GPIO_GND;
    hdrGpios[34] = GPIO_GND;
    hdrGpios[39] = GPIO_GND;

    if( verbose_callback )
    {
        (*verbose_callback)("GPIO chips:\n");
    }

    dt_set_path(dtPath);

    for( i = 0; ; i++ )
    {
        sprintf(pathBuf, "gpio%d", i);
        sprintf(gpiomemIdx, "%d", i);

        aliasP = dt_read_prop("/aliases", pathBuf, NULL);
        if( !aliasP && (i == 0) )
        {
            aliasP = dt_read_prop("/aliases", "gpio", NULL);
            gpiomemIdx[0] = 0;
        }

        if( !aliasP )
        {
            break;
        }

        compatibleP = dt_read_prop(aliasP, "compatible", NULL);
        if( !compatibleP )
        {
            sprintf(pathBuf, "%s/..", aliasP);
            compatibleP = dt_read_prop(pathBuf, "compatible", NULL);
        }

        chipP = gpioFindChip(compatibleP);
        dt_free(compatibleP);

        if( !chipP )
        {
            // Skip the unknown gpio chip
            dt_free(aliasP);
            continue;
        }

        physAddr = dt_parse_addr(aliasP);
        if( physAddr == INVALID_ADDRESS )
        {
            dt_free(aliasP);
            return(gpiod_tolerate(-1));
        }

        instP = gpioCreateInstance(chipP, physAddr, NULL, aliasP);
        if( !instP )
        {
            dt_free(aliasP);
            return(gpiod_tolerate(-1));
        }

        sprintf(pathBuf, "/dev/gpiomem%s", gpiomemIdx);
        instP->memFd = open(pathBuf, O_RDWR | O_SYNC);
    }

    gpioBase = 0;
    numGpios = 0;

    for( i = 0; i < numGpioChips; i++ )
    {
        instP = &gpioChips[i];
        instP->base = gpioBase;
        chipP = instP->chipP;
        instP->numGpios = chipP->interface->gpio_count(instP->privP);

        if( verbose_callback )
        {
            char msgBuf[100];

            snprintf(msgBuf, sizeof(msgBuf), "  %" PRIx64 ": %s (%d gpios)\n",
                instP->physAddr, chipP->name, instP->numGpios);
            (*verbose_callback)(msgBuf);
        }

        if( !instP->numGpios )
        {
            continue;
        }

        numGpios = gpioBase + instP->numGpios;
        gpioBase = ROUND_UP(numGpios, 100);

        if( numGpios > MAX_GPIO_PINS )
        {
            return(gpiod_tolerate(-1));
        }

        namesP = dt_read_prop(instP->dtnodeP, "gpio-line-names", &namesLen);
        endP = namesP + namesLen;

        for( gpio = 0, pP = namesP; gpio < instP->numGpios; gpio++ )
        {
            // Fallback mapping for the two ID_SD/ID_SC EEPROM-ID pins, which some
            // device trees name explicitly instead of via a "PINnn" line-name.
            static const char *idNames[] = { "ID_SD", "ID_SC" };
            static const int idPins[] = { 27, 28 };

            nameP = "-";

            if( pP && (pP < endP) )
            {
                nameP = pP;
                pP += strlen(pP) + 1;

                if( (sscanf(nameP, "PIN%u", &pin) != 1) || (pin < 1) || (pin > NUM_HDR_PINS) )
                {
                    pin = 0;
                    for( i = 0; i < ARRAY_SIZE(idNames); i++ )
                    {
                        if( strcmp(nameP, idNames[i]) == 0 )
                        {
                            pin = idPins[i];
                            break;
                        }
                    }
                }

                if( pin >= 1 )
                {
                    hdrGpios[pin] = instP->base + gpio;

                    if( (pin < firstHdrPin) || (firstHdrPin == GPIO_INVALID) )
                    {
                        firstHdrPin = pin;
                    }

                    if( (pin > lastHdrPin) || (lastHdrPin == GPIO_INVALID) )
                    {
                        lastHdrPin = pin;
                    }
                }
            }

            archNameP = chipP->interface->gpio_get_name(instP->privP, gpio);
            if( !nameP[0] || !archNameP )
            {
                gpioNames[instP->base + gpio] = NULL;
                continue;
            }

            if( strcmp(nameP, archNameP) != 0 )
            {
                if( strcmp(nameP, "-") == 0 )
                {
                    nameP = archNameP;
                }
                else
                {
                    if( snprintf(nameBuf, sizeof(nameBuf), "%s/%s", nameP, archNameP) >=
                        (int)sizeof(nameBuf) )
                    {
                        nameBuf[sizeof(nameBuf) - 1] = '\0';
                    }

                    nameP = nameBuf;
                }
            }

            gpioNames[instP->base + gpio] = strdup(nameP);
        }

        dt_free(namesP);
    }

    // On a board with PINs, show pins 1-40
    if( firstHdrPin == 3 )
    {
        firstHdrPin = 1;
    }

#ifdef HAVE_GPIOD
    // The device-tree walk above follows /aliases/gpioN, which only the
    // Raspberry Pi kernel's device trees carry. Under an upstream device
    // tree (Fedora's kernel on a Pi 5: the RP1's lines come up unnamed, no
    // aliases) it finds nothing and numGpios stays 0 - which every caller
    // reads as "no GPIO" and gives up on, even though the character device
    // already claimed the header controller and can drive all of it. The
    // gpiod chip's own line count is the honest answer then.
    if( (numGpios == 0) && gpiod_backend_active() )
    {
        numGpios = gpiod_backend_num_gpios();

        if( verbose_callback )
        {
            (*verbose_callback)("  (no device-tree gpio aliases; "
                "using the libgpiod chip's line count)\n");
        }
    }
#endif

    return( (int)numGpios );
}

// See gpiolib.h.
// Returns the chip's GPIO count on success (may be 0), or 0 if no chip
// named 'name' is registered, or -1 if the chip was found but its instance could not be
// created.
int
gpiolib_init_by_name(const char *name)
{
const GPIO_CHIP_T *chipP;
GPIO_CHIP_INSTANCE_T *instP;
unsigned gpio;
int pin;
const char *nameP;

    for( pin = 0; pin <= NUM_HDR_PINS; pin++ )
    {
        hdrGpios[pin] = GPIO_INVALID;
    }

    if( verbose_callback )
    {
        (*verbose_callback)("GPIO chips:\n");
    }

    chipP = gpioFindChip(name);
    if( !chipP )
    {
        return(0);
    }

    instP = gpioCreateInstance(chipP, 0, NULL, NULL);
    if( !instP )
    {
        return(-1);
    }

    instP->numGpios = chipP->interface->gpio_count(instP->privP);
    numGpios = instP->numGpios;

    for( gpio = 0; gpio < instP->numGpios; gpio++ )
    {
        nameP = chipP->interface->gpio_get_name(instP->privP, gpio);
        if( !nameP )
        {
            gpioNames[instP->base + gpio] = NULL;
            continue;
        }

        gpioNames[gpio] = strdup(nameP);
    }

    if( instP->numGpios && verbose_callback )
    {
        char msgBuf[100];

        snprintf(msgBuf, sizeof(msgBuf), "  %s (%d gpios)\n", chipP->name, instP->numGpios);
        (*verbose_callback)(msgBuf);
    }

    return( (int)numGpios );
}

// See gpiolib.h.
// Returns 0 on success, or errno via open()/mmap() failure or -1 if a chip's
// gpio_probe_instance() failed.
int
gpiolib_mmap(void)
{
int pageSize;
int memFd;
unsigned i, align;
GPIO_CHIP_INSTANCE_T *instP;
const GPIO_CHIP_T *chipP;
void *gpioMapP;
void *newPrivP;

    pageSize = getpagesize();
    memFd = -1;

    for( i = 0; i < numGpioChips; i++ )
    {
        instP = &gpioChips[i];
        chipP = instP->chipP;

        align = instP->physAddr & (pageSize - 1);

        if( instP->memFd >= 0 )
        {
            gpioMapP = mmap(
                NULL,                   /* Any address in our space will do */
                chipP->size + align,    /* Map length */
                PROT_READ | PROT_WRITE, /* Enable reading & writing */
                MAP_SHARED,             /* Shared with other processes */
                instP->memFd,           /* File to map */
                0                       /* Offset to GPIO peripheral */
                );
        }
        else
        {
            if( memFd < 0 )
            {
                memFd = open("/dev/mem", O_RDWR | O_SYNC);
                if( memFd < 0 )
                {
                    // The usual state on a distribution kernel: no gpiomem
                    // and CONFIG_STRICT_DEVMEM. Fatal only without the
                    // libgpiod backend to fall back on.
                    return(gpiod_tolerate_mmap(errno));
                }
            }

            gpioMapP = mmap(
                NULL,                     /* Any address in our space will do */
                chipP->size + align,      /* Map length */
                PROT_READ | PROT_WRITE,   /* Enable reading & writing */
                MAP_SHARED,               /* Shared with other processes */
                memFd,                    /* File to map */
                instP->physAddr - align   /* Offset to GPIO peripheral */
                );
        }

        if( gpioMapP == MAP_FAILED )
        {
            return(gpiod_tolerate_mmap(errno));
        }

        newPrivP = chipP->interface->gpio_probe_instance(instP->privP,
            (void *)((char *)gpioMapP + align));
        if( !newPrivP )
        {
            return(gpiod_tolerate_mmap(-1));
        }

        instP->privP = newPrivP;
    }

    return(0);
}

// See gpiolib.h.
void
gpiolib_set_verbose(void (*callback)(const char *))
{
    verbose_callback = callback;

#ifdef HAVE_GPIOD
    gpiod_backend_set_verbose(callback);
#endif
}
