#include "fakes.h"

Settings settings;
Seen seen;
bool padGriffeIsOpen = true;

void sendPointer(int dx, int dy) {
    seen.moves++;
}

void sendButton(int button, bool down) {
    if (down) seen.clicks[button]++;
}

void forgetLastClick(void) {}

void sendScroll(int dx, int dy, int phase, int inertia) {
    if (inertia)
        seen.inertiaScrolls++;
    else
        seen.scrolls++;
    seen.scrollX += dx;
    seen.scrollY += dy;
}

void sendSwipe(int axis, double offset, double speed, int phase) {
    seen.swipes++;
    seen.swipeAxis = axis;
    seen.swipeOffset = offset;
    seen.swipePhase = phase;
}

void sendZoom(double amount, int phase) {
    seen.zooms++;
    seen.zoom += amount;
}

bool sendDrawing(int message, const double *values, int count) {
    seen.drawing[message]++;
    return padGriffeIsOpen;
}

void runAction(Action action) {
    seen.actions[action]++;
}

pid_t frontApp(void) {
    return 1;
}

void writeLog(const char *format, ...) {}
