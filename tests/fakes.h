#pragma once
#include "../src/touchpad.h"

typedef struct {
    int moves, scrolls, inertiaScrolls, swipes, zooms;
    int clicks[2], actions[ACTION_COUNT], drawing[5];
    double scrollX, scrollY, zoom, swipeOffset;
    int swipeAxis, swipePhase;
} Seen;

extern Seen seen;
extern bool padGriffeIsOpen;
