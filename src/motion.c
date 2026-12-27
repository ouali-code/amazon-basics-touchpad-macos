#include "touchpad.h"
#include <math.h>

#define INERTIA_START 120
#define INERTIA_STOP 15
#define INERTIA_DECAY 0.325

int heldButton = -1;

static struct {
    double speedX, speedY, time;
    int state;
} inertia;

void movePointer(double dx, double dy) {
    static double restX, restY;
    restX += dx;
    restY += dy;
    int x = (int)restX, y = (int)restY;
    if (!x && !y) return;
    restX -= x;
    restY -= y;
    sendPointer(x, y);
}

void holdButton(int button, bool down) {
    if (down) heldButton = button;
    sendButton(button, down);
    if (!down) heldButton = -1;
}

void click(int button) {
    holdButton(button, true);
    holdButton(button, false);
}

void scrollBy(double dx, double dy, int phase, int inertiaPhase) {
    static double restX, restY;
    if (phase == PHASE_BEGAN) restX = restY = 0;
    restX += dx;
    restY += dy;
    int x = (int)restX, y = (int)restY;
    restX -= x;
    restY -= y;
    bool nothingNew = !x && !y && (phase == PHASE_CHANGED || inertiaPhase == INERTIA_CONTINUES);
    if (!nothingNew) sendScroll(x, y, phase, inertiaPhase);
}

bool inertiaRunning(void) {
    return inertia.state != INERTIA_NONE;
}

void startInertia(double speedX, double speedY, double time) {
    if (hypot(speedX, speedY) < INERTIA_START) return;
    inertia.speedX = speedX;
    inertia.speedY = speedY;
    inertia.time = time;
    inertia.state = INERTIA_BEGAN;
}

void stopInertia(void) {
    if (inertia.state == INERTIA_CONTINUES) scrollBy(0, 0, PHASE_NONE, INERTIA_ENDED);
    inertia.state = INERTIA_NONE;
}

void continueInertia(double time) {
    if (!inertiaRunning()) return;
    double dt = fmin(time - inertia.time, 0.05);
    inertia.time = time;
    scrollBy(inertia.speedX * dt, inertia.speedY * dt, PHASE_NONE, inertia.state);
    inertia.state = INERTIA_CONTINUES;

    double decay = exp(-dt / INERTIA_DECAY);
    inertia.speedX *= decay;
    inertia.speedY *= decay;
    if (hypot(inertia.speedX, inertia.speedY) < INERTIA_STOP) stopInertia();
}
