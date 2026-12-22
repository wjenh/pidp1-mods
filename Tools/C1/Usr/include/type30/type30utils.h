// This declares several utility routines for using the lightpen with the Type 30 display.
// It includes:
// void findPen(int *xP, int *yP)
//    Display a scanning raster, return the coordinates of a lightpen hit.
//    Sets the pen's aperture to PEN_APERTURE200.
//    Does not return until a hit is detected.
// int trackPen(int *xP, int *yP)
//    Draw an invisible tracking target around the passed coordinates.
//    If a hit occurs, update the coordinates and return 1, else return 0.
// void trackingParameters(int aperture, int spacing)
//    Set the pen's aperture and the spacing of the target's dots for trackPen().
//    A value of 0 leaves the current setting unchanged.
// void targetCross(int x, int y, int brightness)
//    Draw a cross centered on the passed coordinates.
//    It is generally used with trackPen() with its coordinates updated
//    with trackPen()'s results.
//
// 22-Dec-2026 claude - trackingParameters described, targetCross declared void as it is defined.

#ifndef TYPE30UTILS_H
#define TYPE30UTILS_H

#pragma library(type30)

void findPen(int *xP, int *yP);
void trackingParameters(int aperture, int spacing);
int trackPen(int *xP, int *yP);
void targetCross(int x, int y, int brightness);

#endif
