/* pdp1/lightpen.h - the light pen's aperture, shared by the Type 30 and
   the Type 340 (<pdp1/type30.h> and <pdp1/type340.h> include it).
   The aperture is the diameter, in screen units, within which a drawn
   point is a hit, a point less than half of it from the pen.
   The six sizes are the original pen's aperture attachments (Am1Includes
   LIGHTPEN/lightpen.ah).

   The emulator's configuration (its aperture setting) is applied as the
   machine starts, over a size a program sets in its first instructions,
   so set it once the program is running, or again later.
   01-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_LIGHTPEN_H
#define _C1_PDP1_LIGHTPEN_H

#define PEN_APERTURE050 6
#define PEN_APERTURE100 11
#define PEN_APERTURE150 17
#define PEN_APERTURE200 22
#define PEN_APERTURE250 28
#define PEN_APERTURE300 33

void pen_aperture(int diameter);    /* 1 to 63 */

#endif
