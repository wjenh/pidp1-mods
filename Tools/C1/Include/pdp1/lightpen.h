// pdp1/lightpen.h - the light pen's aperture,
// shared by the Type 30 and the Type 340, both <pdp1/type30.h> and <pdp1/type340.h> include this.
// A hit and its location come from each display's calls.
// For the Type 340 that is t340_pen in <pdp1/type340.h>, and for the Type 30
// the value each call in <pdp1/type30.h> returns.
// The aperture is the diameter in screen units within which a drawn point is a hit.
// The six defined sizes are the original pen's aperture attachments' diameters
// in hundredths of an inch, from Am1Includes LIGHTPEN/lightpen.ah.
//
// The emulator's configuration file aperture setting is applied when the pidp1 starts.
//
// When a lightpen hit occurs, cks flag 0 is set.
// It is cleared by the next dpy instruction issued when using the Type 30 IOTs.
// The Type 340 display does not use this.
//
// 07-Dec-2026 wje - edit for release, add the hit detection and flag clear functions.
// 16-Dec-2026 claude - comments cleaned for the release.
// 17-Dec-2026 claude - the header promises only pen_aperture and leaves the hit to each display.
// 19-Dec-2026 claude - comments cleaned for the release.
// 19-Dec-2026 wje - verified

#ifndef _C1_PDP1_LIGHTPEN_H
#define _C1_PDP1_LIGHTPEN_H

#define PEN_APERTURE050 6
#define PEN_APERTURE100 11
#define PEN_APERTURE150 17
#define PEN_APERTURE200 22
#define PEN_APERTURE250 28
#define PEN_APERTURE300 33

void pen_aperture(int diameter);    // 1 to 63

#endif
