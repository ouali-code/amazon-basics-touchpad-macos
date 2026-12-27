#include <stdio.h>
#include <string.h>
#include "hand.h"

double clockTime = 100;
int failures;

void check(const char *name, bool passed) {
    printf("%s %s\n", passed ? "ok  " : "FAIL", name);
    failures += !passed;
}

void useDefaultSettings(void) {
    settings = (Settings){
        .pointerSpeed = 1,
        .scrollSpeed = 1,
        .tapToClick = true,
        .naturalScroll = true,
        .edgeUp = {ACTION_BRIGHTER, ACTION_VOLUME_UP},
        .edgeDown = {ACTION_DARKER, ACTION_VOLUME_DOWN},
        .corner = {ACTION_OPEN_APP, ACTION_MUTE},
        .slideFromLeft = ACTION_SPOTLIGHT,
    };
    memset(settings.enabled, true, sizeof settings.enabled);
}

void restart(void) {
    releaseEverything();
    memset(&seen, 0, sizeof seen);
    clockTime += 1;
}

void touch(int fingers, const Spot *spots, bool pressed) {
    uint8_t report[REPORT_LENGTH] = {4};
    for (int i = 0; i < fingers; i++) {
        uint16_t x = spots[i].x / MM_PER_COUNT, y = spots[i].y / MM_PER_COUNT;
        uint8_t bytes[] = {3 | i << 2, x & 255, x >> 8, y & 255, y >> 8};
        memcpy(report + 1 + i * 5, bytes, sizeof bytes);
    }
    report[28] = fingers;
    report[29] = pressed;
    clockTime += 0.008;
    Frame frame;
    readReport(report, sizeof report, clockTime, &frame);
    handleFrame(&frame);
    handleTick(clockTime);
}

void touchWithSameNumber(void) {
    uint8_t report[REPORT_LENGTH] = {4};
    for (int i = 0; i < 5; i++) {
        uint8_t bytes[] = {3, 200, 2, 200, 1};
        memcpy(report + 1 + i * 5, bytes, sizeof bytes);
    }
    report[28] = 5;
    clockTime += 0.008;
    Frame frame;
    readReport(report, sizeof report, clockTime, &frame);
    handleFrame(&frame);
}

void lift(void) {
    touch(0, NULL, false);
}

void hold(int fingers, const Spot *spots, int frames) {
    for (int i = 0; i < frames; i++) touch(fingers, spots, false);
}

void press(int fingers, const Spot *spots, int frames) {
    for (int i = 0; i < frames; i++) touch(fingers, spots, true);
}

void touchMoved(int fingers, const Spot *spots, double dx, double dy) {
    Spot moved[MAX_FINGERS];
    for (int i = 0; i < fingers; i++) moved[i] = (Spot){spots[i].x + dx, spots[i].y + dy};
    touch(fingers, moved, false);
}

void slide(int fingers, const Spot *spots, double dx, double dy, int frames) {
    for (int i = 0; i < frames; i++) touchMoved(fingers, spots, dx * i, dy * i);
}

void slideOne(double x, double y, double dx, double dy) {
    slide(1, (Spot[]){{x, y}}, dx, dy, 30);
    lift();
}

void slidePair(double x, double y, double dx, double dy) {
    slide(2, (Spot[]){{x, y}, {x + 20, y}}, dx, dy, 30);
    lift();
}

void spreadHand(double from, double step) {
    for (int i = 0; i < 30; i++) {
        double k = from + step * i;
        touch(4, (Spot[]){{40 - k, 60}, {60, 45 - k}, {80, 45 - k}, {100 + k, 60}}, false);
    }
    lift();
}

void spreadPair(void) {
    for (int i = 0; i < 30; i++) touch(2, (Spot[]){{70 - i * 0.5, 50}, {80 + i * 0.5, 50}}, false);
    lift();
}

void tap(int fingers, const Spot *spots) {
    hold(fingers, spots, 8);
    lift();
}

void letTimePass(double seconds) {
    double end = clockTime + seconds;
    while (clockTime < end) handleTick(clockTime += 0.008);
}

void slideHandWithLateFinger(double dx, double dy) {
    for (int i = 0; i < 40; i++) touchMoved(i < 12 ? 3 : 4, HAND, dx * i, dy * i);
    lift();
}

void rest(int frames) {
    for (int i = 0; i < frames; i++) touchMoved(2, LETTER_PAIR, 0.05 * (i % 3), 0);
}

void drawLetter(void) {
    restart();
    rest(50);
    slide(2, LETTER_PAIR, 1, 0, 10);
    lift();
}

static int actionsSeen(void) {
    int total = 0;
    for (int i = 1; i < ACTION_COUNT; i++) total += seen.actions[i];
    return total;
}

bool only(Action action, int times) {
    return actionsSeen() == times && seen.actions[action] == times;
}

bool onlyRepeated(Action action, int atLeast) {
    return seen.actions[action] >= atLeast && actionsSeen() == seen.actions[action];
}

bool quiet(void) {
    return !seen.moves && !seen.scrolls && !seen.zooms && !seen.clicks[LEFT] && !seen.clicks[RIGHT];
}

bool drew(int starts, int ends, int cancels) {
    return seen.drawing[DRAWING_START] == starts && seen.drawing[DRAWING_END] == ends &&
        seen.drawing[DRAWING_CANCEL] == cancels;
}
