// This declares several utility routines for using the lighntpen with the Type 30 display.
// It includes:
// void findPen(int *xP, int *yP)
//    Display a scanning raster, return the coordinates of a lighpen hit.
//    Does not return until a hit is detected.
// int trackPen(int *xP, int *yP)
//    Draw an invisible tracking target around the passed coordinates.
//    If a hit occurs, update the coordinates and return 1, else return 0.
// void trackPen(int *xP, int *yP)
//    Draw an invisible tracking target around the passed coordinates.
//    If a hit occurs, update the coordinates and return 1, else return 0.
// void targetCross(int x, int y, int brightness)
//    Draw a cross centered on the passed coordinates.
//    It is generally used with trackPen() with its coordinated updated
//    with trackPen()'s results.

#ifndef TYPE30UTILS_H
#define TYPE30UTILS_H

#pragma library(type30)

void findPen(int *xP, int *yP);
void trackingParameters(int aperture, int spacing);
int trackPen(int *xP, int *yP);
int targetCross(int x, int y, int brightness);

#endif
