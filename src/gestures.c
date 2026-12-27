#include "touchpad.h"
#include <math.h>
#include <string.h>

#define EDGE 8.0
#define CORNER 14.0
#define SWIPE_LENGTH 55.0
#define PINCH_LENGTH 22.0
#define ZOOM_LENGTH 45.0
#define EDGE_STEP 5.0
#define TAB_STEP 22.0
#define MINIMIZE_LENGTH 12.0
#define TAP_TIME 0.22
#define DOUBLE_TAP_TIME 0.25

typedef struct {
    int count;
    double sumX, sumY;
    double bestX, bestY, best;
    Finger before[MAX_FINGERS], after[MAX_FINGERS];
} Movement;

static struct {
    bool active, moved, clicked;
    int maxFingers;
    double start, startX, startY;
    double travel[8], pressTravel, closeTime;

    struct {
        enum { EDGE_OFF, EDGE_TOUCHED, EDGE_SLIDING } state;
        int side;
        double y, sumX, sumY;
    } edge;

    struct {
        bool zooming;
        int inward;
        double slideX, slideY, firstDistance, distance;
    } pair;

    struct {
        bool active;
        enum { FREE, VERTICAL_ONLY, HORIZONTAL_ONLY } lock;
        double speedX, speedY, lastMove, end;
    } scroll;

    struct {
        bool active, tabs, done, dragging;
        int fingers, axis;
        double sumX, sumY, growth, landed;
        double start, lastDrag, tabTravel, offset, speed;
    } multi;
} g;

typedef struct {
    double dx, dy, slide, distance, spread;
} PairMove;

static Frame last;
static double pendingRightClick = -1;

static double pointerGain(double speed) {
    return settings.pointerSpeed * (6 + 14 * fmin(speed / 350, 1));
}

static double scrollGain(double speed) {
    int direction = settings.naturalScroll ? 1 : -1;
    return settings.scrollSpeed * direction * (9 + 16 * fmin(speed / 400, 1));
}

static double fingerDistance(const Frame *f) {
    return hypot(f->finger[0].x - f->finger[1].x, f->finger[0].y - f->finger[1].y);
}

static bool isFingerPair(const Frame *f) {
    if (f->count != 2) return false;
    for (int i = 0; i < 2; i++) {
        Finger finger = f->finger[i];
        if (finger.x < 5 || finger.x > PAD_WIDTH - 5 || finger.y > PAD_HEIGHT - 4) return false;
    }
    return fingerDistance(f) < 60 && fabs(f->finger[0].y - f->finger[1].y) < 30;
}

static double averageRadius(const Finger *finger, int count) {
    double centerX = 0, centerY = 0, radius = 0;
    for (int i = 0; i < count; i++) {
        centerX += finger[i].x / count;
        centerY += finger[i].y / count;
    }
    for (int i = 0; i < count; i++)
        radius += hypot(finger[i].x - centerX, finger[i].y - centerY) / count;
    return radius;
}

static Movement measure(const Frame *f) {
    Movement m = {.best = -1};
    for (int i = 0; i < f->count; i++) {
        for (int j = 0; j < last.count; j++) {
            Finger after = f->finger[i], before = last.finger[j];
            if (after.id != before.id) continue;
            double dx = after.x - before.x, dy = after.y - before.y, length = hypot(dx, dy);
            if (length > 25) continue;

            m.before[m.count] = before;
            m.after[m.count++] = after;
            m.sumX += dx;
            m.sumY += dy;
            g.travel[after.id] += length;
            if (g.travel[after.id] > 2) g.moved = true;
            if (length > m.best) {
                m.best = length;
                m.bestX = dx;
                m.bestY = dy;
            }
            break;
        }
    }
    return m;
}

static void begin(const Frame *f) {
    stopInertia();
    drawingReset();
    memset(&g, 0, sizeof g);
    g.active = true;
    g.start = f->time;
    g.scroll.end = -1;
    g.startX = f->finger[0].x;
    g.startY = g.edge.y = f->finger[0].y;

    bool onRight = g.startX > PAD_WIDTH - EDGE, onLeft = g.startX < EDGE;
    g.edge.side = onRight ? RIGHT : LEFT;
    if (f->count == 1 && (onLeft || onRight) && settings.edgeUp[g.edge.side])
        g.edge.state = EDGE_TOUCHED;
}

static void endSwipeZoomOrDrag(void) {
    if (g.multi.dragging) {
        g.multi.dragging = false;
        holdButton(LEFT, false);
        forgetLastClick();
    }
    if (g.multi.axis) {
        sendSwipe(g.multi.axis, g.multi.offset, g.multi.speed, PHASE_ENDED);
        g.multi.axis = SWIPE_NONE;
    }
    if (g.pair.zooming) {
        sendZoom(0, PHASE_ENDED);
        g.pair.zooming = false;
    }
}

static void endScroll(double time, bool withInertia) {
    if (!g.scroll.active) return;
    scrollBy(0, 0, PHASE_ENDED, INERTIA_NONE);
    g.scroll.active = false;
    g.scroll.end = time;
    if (withInertia && time - g.scroll.lastMove < 0.05)
        startInertia(g.scroll.speedX, g.scroll.speedY, time);
}

static void sendPendingRightClick(void) {
    if (pendingRightClick < 0) return;
    pendingRightClick = -1;
    click(RIGHT);
}

static void followPhysicalButton(const Frame *f) {
    if (f->pressed && !last.pressed) {
        if (g.multi.dragging) endSwipeZoomOrDrag();
        endScroll(f->time, false);
        stopInertia();
        g.clicked = true;
        g.pressTravel = 0;
        holdButton(isFingerPair(f) && g.closeTime > 0.03 ? RIGHT : LEFT, true);
    } else if (!f->pressed && last.pressed && heldButton >= 0) {
        holdButton(heldButton, false);
    }
}

static void moveWithButtonDown(const Movement *m, double dt) {
    if (m->best <= 0) return;
    g.pressTravel += m->best;
    if (g.pressTravel <= 1) return;
    double gain = pointerGain(m->best / dt);
    movePointer(m->bestX * gain, m->bestY * gain);
}

static const char *multiFingerResult(void) {
    if (g.multi.axis == SWIPE_HORIZONTAL) return "desktop";
    if (g.multi.axis == SWIPE_VERTICAL) return "vertical";
    if (g.multi.axis == SWIPE_PINCH) return "pinch";
    if (g.multi.dragging) return "drag";
    if (g.multi.tabs) return "tabs";
    return g.multi.done ? "minimize" : "nothing";
}

static void endMultiFinger(void) {
    bool recognized = g.multi.axis || g.multi.tabs || g.multi.done;
    bool moved = hypot(g.multi.sumX, g.multi.sumY) > 2 || fabs(g.multi.growth) > 2;
    if (g.multi.fingers && (recognized || moved)) {
        writeLog("gesture: %d fingers, right %.0f down %.0f spread %.0f mm -> %s", g.multi.fingers,
            g.multi.sumX, g.multi.sumY, g.multi.growth, multiFingerResult());
    }
    endSwipeZoomOrDrag();
    g.multi.fingers = 0;
    g.multi.tabs = g.multi.done = false;
    g.multi.sumX = g.multi.sumY = g.multi.growth = 0;
}

static void addFinger(const Frame *f) {
    bool openingMissionControl = g.multi.axis == SWIPE_VERTICAL && g.multi.sumY < 0;
    if (g.multi.axis && g.multi.fingers == 3 && f->time - g.multi.start < 0.35 &&
        !openingMissionControl) {
        sendSwipe(g.multi.axis, 0, 0, PHASE_ENDED);
        g.multi.axis = SWIPE_NONE;
    }
    if (g.multi.dragging && f->time - g.multi.start < 0.2) endSwipeZoomOrDrag();
    g.multi.fingers = f->count;
    g.multi.landed = f->time;
}

static void startSwipe(int axis, double direction, double time) {
    g.multi.axis = axis;
    g.multi.offset = copysign(0.02, direction);
    g.multi.speed = 0;
    g.multi.start = time;
    g.moved = true;
    sendSwipe(axis, g.multi.offset, 0, PHASE_BEGAN);
}

static void startDrag(double time) {
    g.multi.dragging = true;
    g.multi.start = g.multi.lastDrag = time;
    forgetLastClick();
    holdButton(LEFT, true);
}

static void chooseMultiFingerGesture(double time, double dx) {
    bool four = g.multi.fingers >= 4;
    double slide = hypot(g.multi.sumX, g.multi.sumY), growth = fabs(g.multi.growth);
    if (time - g.multi.landed <= (four ? 0.015 : 0.045)) return;

    if (four && growth > 5 && growth > slide) {
        if (settings.enabled[GESTURE_APPS]) startSwipe(SWIPE_PINCH, -g.multi.growth, time);
        return;
    }
    if (slide <= (four ? 5 : 3) || slide <= growth) return;

    bool horizontal = fabs(g.multi.sumX) > fabs(g.multi.sumY);
    g.moved = true;
    if (!four && settings.threeFingerDrag) {
        startDrag(time);
    } else if (four && horizontal) {
        if (!settings.enabled[GESTURE_TABS]) return;
        g.multi.tabs = true;
        g.multi.tabTravel = copysign(TAB_STEP * 0.6, g.multi.sumX) - dx;
    } else if (four && g.multi.sumY > 0) {
        if (!settings.enabled[GESTURE_MINIMIZE] || g.multi.sumY <= MINIMIZE_LENGTH) return;
        g.multi.done = true;
        runAction(ACTION_MINIMIZE);
    } else if (horizontal) {
        if (settings.enabled[GESTURE_DESKTOPS])
            startSwipe(
                SWIPE_HORIZONTAL, settings.naturalScroll ? -g.multi.sumX : g.multi.sumX, time);
    } else if (settings.enabled[GESTURE_OVERVIEW]) {
        startSwipe(SWIPE_VERTICAL, -g.multi.sumY, time);
    }
}

static void continueSwipe(double dx, double dy, double growth, double dt) {
    double step = 0;
    if (g.multi.axis == SWIPE_PINCH) step = -growth / PINCH_LENGTH;
    if (g.multi.axis == SWIPE_VERTICAL) step = -dy / SWIPE_LENGTH;
    if (g.multi.axis == SWIPE_HORIZONTAL) step = (settings.naturalScroll ? -dx : dx) / SWIPE_LENGTH;
    g.multi.offset += step;
    g.multi.speed += 0.4 * (step / dt - g.multi.speed);
    if (step != 0) sendSwipe(g.multi.axis, g.multi.offset, 0, PHASE_CHANGED);
}

static void changeTab(double dx) {
    g.multi.tabTravel += dx;
    if (fabs(g.multi.tabTravel) < TAB_STEP) return;
    runAction(g.multi.tabTravel > 0 ? ACTION_NEXT_TAB : ACTION_PREVIOUS_TAB);
    g.multi.tabTravel -= copysign(TAB_STEP, g.multi.tabTravel);
}

static void handleMultiFinger(const Frame *f, const Movement *m, double dt) {
    if (!g.multi.active) {
        endScroll(f->time, false);
        if (g.pair.zooming) endSwipeZoomOrDrag();
        g.multi.active = true;
        g.edge.state = EDGE_OFF;
    }
    if (!g.multi.fingers) {
        g.multi.sumX = g.multi.sumY = g.multi.growth = 0;
        g.multi.axis = SWIPE_NONE;
    }
    if (f->count > g.multi.fingers) addFinger(f);
    if (g.multi.dragging) g.multi.lastDrag = f->time;
    if (m->count < 2 || g.multi.done) return;

    double dx = m->sumX / m->count, dy = m->sumY / m->count;
    double growth = averageRadius(m->after, m->count) - averageRadius(m->before, m->count);
    g.multi.sumX += dx;
    g.multi.sumY += dy;
    g.multi.growth += growth;

    if (g.multi.axis)
        continueSwipe(dx, dy, growth, dt);
    else if (!g.multi.tabs && !g.multi.dragging)
        chooseMultiFingerGesture(f->time, dx);

    if (g.multi.dragging) {
        double gain = pointerGain(hypot(dx, dy) / dt);
        movePointer(dx * gain, dy * gain);
    }
    if (g.multi.tabs) changeTab(dx);
}

static int inwardDirection(const Frame *f) {
    double left = fmin(f->finger[0].x, f->finger[1].x);
    double right = fmax(f->finger[0].x, f->finger[1].x);
    if (settings.enabled[GESTURE_NOTIFICATIONS] && right > PAD_WIDTH - 10) return -1;
    return settings.slideFromLeft && left < 10 ? 1 : 0;
}

static bool handleSlideFromEdge(void) {
    bool wrongWay = g.pair.slideX * g.pair.inward < -1;
    bool mostlyVertical = fabs(g.pair.slideY) > 1.5 && fabs(g.pair.slideY) > fabs(g.pair.slideX);
    if (wrongWay || mostlyVertical) g.pair.inward = 0;
    if (!g.pair.inward) return false;

    if (g.pair.slideX * g.pair.inward > 8) {
        runAction(g.pair.inward < 0 ? ACTION_NOTIFICATIONS : settings.slideFromLeft);
        g.pair.inward = 0;
        g.multi.active = g.moved = true;
    }
    return true;
}

static void handleZoom(const PairMove *move) {
    double spread = move->spread, slide = move->slide;
    bool starts = spread > 3 && spread > 1.5 * slide;
    if (settings.enabled[GESTURE_ZOOM] && !g.scroll.active && !g.pair.zooming && starts) {
        g.pair.zooming = g.moved = true;
        g.pair.distance = move->distance;
        sendZoom(0, PHASE_BEGAN);
    }
    if (!g.pair.zooming || move->distance == g.pair.distance) return;
    sendZoom((move->distance - g.pair.distance) / ZOOM_LENGTH, PHASE_CHANGED);
    g.pair.distance = move->distance;
}

static void startScroll(void) {
    double x = fabs(g.pair.slideX), y = fabs(g.pair.slideY);
    g.scroll.active = true;
    g.scroll.speedX = g.scroll.speedY = 0;
    g.scroll.lock = FREE;
    if (x > 2 * y) g.scroll.lock = HORIZONTAL_ONLY;
    if (y > 2 * x) g.scroll.lock = VERTICAL_ONLY;
}

static void handleScroll(const PairMove *move, double time, double dt) {
    bool idle = !g.scroll.active && !g.pair.zooming;
    bool starts = idle && move->slide > 0.8 && move->spread < 1.5 * move->slide;
    if (starts) startScroll();
    if (!g.scroll.active) return;

    double dx = g.scroll.lock == VERTICAL_ONLY ? 0 : move->dx;
    double dy = g.scroll.lock == HORIZONTAL_ONLY ? 0 : move->dy;
    double speed = hypot(dx, dy) / dt, gain = scrollGain(speed);
    if (speed > 0) g.scroll.lastMove = time;
    g.scroll.speedX += 0.35 * (dx * gain / dt - g.scroll.speedX);
    g.scroll.speedY += 0.35 * (dy * gain / dt - g.scroll.speedY);
    scrollBy(dx * gain, dy * gain, starts ? PHASE_BEGAN : PHASE_CHANGED, INERTIA_NONE);
}

static void handleTwoFingers(const Frame *f, const Movement *m, double dt) {
    g.edge.state = EDGE_OFF;
    if (last.count < 2) {
        drawingFingersLanded(f->time);
        g.pair.inward = inwardDirection(f);
    }
    if (m->count != 2) return;

    PairMove move = {.dx = m->sumX / 2, .dy = m->sumY / 2, .distance = fingerDistance(f)};
    g.pair.slideX += move.dx;
    g.pair.slideY += move.dy;
    if (g.pair.inward && handleSlideFromEdge()) return;

    if (g.pair.firstDistance == 0) {
        g.pair.firstDistance = g.pair.distance = fingerDistance(&last);
    }
    move.slide = hypot(g.pair.slideX, g.pair.slideY);
    move.spread = fabs(move.distance - g.pair.firstDistance);
    handleZoom(&move);
    handleScroll(&move, f->time, dt);
}

static void slideOnEdge(const Frame *f, const Movement *m) {
    Action up = settings.edgeUp[g.edge.side], down = settings.edgeDown[g.edge.side];
    double y = f->finger[0].y;
    g.edge.sumX += m->sumX;
    g.edge.sumY += m->sumY;

    if (g.edge.state == EDGE_TOUCHED) {
        if (fabs(g.edge.sumX) > 3 && fabs(g.edge.sumX) > fabs(g.edge.sumY)) {
            g.edge.state = EDGE_OFF;
        } else if (fabs(g.edge.sumY) > 3) {
            g.edge.state = EDGE_SLIDING;
            g.moved = true;
            g.edge.y = y;
            runAction(g.edge.sumY < 0 ? up : down);
        }
        return;
    }
    while (fabs(y - g.edge.y) >= EDGE_STEP) {
        bool goingUp = y < g.edge.y;
        runAction(goingUp ? up : down);
        g.edge.y += goingUp ? -EDGE_STEP : EDGE_STEP;
    }
}

static void handleOneFinger(const Frame *f, const Movement *m, double dt) {
    endScroll(f->time, true);
    if (g.pair.zooming) {
        endSwipeZoomOrDrag();
        g.scroll.end = f->time;
    }
    g.pair.slideX = g.pair.slideY = g.pair.firstDistance = 0;
    if (f->count != 1 || m->count != 1) return;

    if (g.edge.state) {
        slideOnEdge(f, m);
        return;
    }
    bool justScrolled = g.scroll.end > 0 && f->time - g.scroll.end < 0.15;
    if (justScrolled || g.travel[f->finger[0].id] <= 0.5) return;
    stopInertia();
    sendPendingRightClick();
    double gain = pointerGain(m->best / dt);
    movePointer(m->bestX * gain, m->bestY * gain);
}

static Action touchedCorner(void) {
    if (g.startY >= CORNER) return ACTION_NONE;
    if (g.startX < CORNER) return settings.corner[LEFT];
    if (g.startX > PAD_WIDTH - CORNER) return settings.corner[RIGHT];
    return ACTION_NONE;
}

static void handleTap(double time) {
    int fingers = g.maxFingers;
    if (fingers == 2 && g.closeTime < 0.02) fingers = 1;

    if (fingers == 2 && pendingRightClick >= 0) {
        pendingRightClick = -1;
        runAction(ACTION_SMART_ZOOM);
        return;
    }
    sendPendingRightClick();
    if (fingers == 2) {
        pendingRightClick = time;
        if (!settings.enabled[GESTURE_SMART_ZOOM]) sendPendingRightClick();
    } else if (fingers == 3) {
        if (settings.enabled[GESTURE_MIDDLE_CLICK]) runAction(ACTION_MIDDLE_CLICK);
    } else if (fingers >= 4) {
        if (settings.enabled[GESTURE_SCREENSHOT]) runAction(ACTION_SCREENSHOT);
    } else if (touchedCorner()) {
        runAction(touchedCorner());
    } else {
        click(LEFT);
    }
}

static void end(const Frame *f) {
    endMultiFinger();
    bool shortTouch = !g.moved && !g.clicked && f->time - g.start < TAP_TIME;
    if (settings.tapToClick && shortTouch) handleTap(f->time);
    g.active = false;
}

void handleFrame(const Frame *f) {
    double dt = f->time - last.time;
    if (dt <= 0.0005 || dt > 0.1) dt = 0.008;

    if (f->count && !g.active) begin(f);
    if (f->count > g.maxFingers) g.maxFingers = f->count;
    if (drawingHandles(f)) {
        if (!f->count) g.active = false;
        last = *f;
        return;
    }

    Movement m = measure(f);
    if (isFingerPair(f) && last.count == 2) g.closeTime += dt;
    followPhysicalButton(f);

    if (f->pressed) {
        moveWithButtonDown(&m, dt);
    } else if (f->count >= 3) {
        handleMultiFinger(f, &m, dt);
    } else if (g.multi.active) {
        bool dragContinues = g.multi.dragging && f->count && f->time - g.multi.lastDrag <= 0.1;
        if (!dragContinues) endMultiFinger();
    } else if (f->count == 2) {
        handleTwoFingers(f, &m, dt);
    } else {
        handleOneFinger(f, &m, dt);
    }

    if (!f->count && g.active) end(f);
    last = *f;
}

static bool twoFingersResting(void) {
    bool busy = g.multi.active || g.clicked || g.scroll.active || g.pair.zooming || g.pair.inward;
    return isFingerPair(&last) && g.maxFingers == 2 && !busy &&
        hypot(g.pair.slideX, g.pair.slideY) < 0.8;
}

void handleTick(double time) {
    continueInertia(time);
    bool maybeSecondTap = g.active && !g.moved && time - g.start < TAP_TIME;
    if (pendingRightClick >= 0 && time - pendingRightClick >= DOUBLE_TAP_TIME && !maybeSecondTap)
        sendPendingRightClick();
    drawingTick(&last, time, twoFingersResting());
}

bool gesturesBusy(void) {
    return g.active || inertiaRunning() || pendingRightClick >= 0;
}

void releaseEverything(void) {
    drawingCancel();
    stopInertia();
    endSwipeZoomOrDrag();
    endScroll(0, false);
    if (heldButton >= 0) holdButton(heldButton, false);
    memset(&last, 0, sizeof last);
    memset(&g, 0, sizeof g);
    pendingRightClick = -1;
}
