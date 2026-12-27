#pragma once
#include "fakes.h"

typedef struct {
    double x, y;
} Spot;

static const Spot ONE[] = {{60, 50}};
static const Spot PAIR[] = {{60, 50}, {80, 50}};
static const Spot LETTER_PAIR[] = {{60, 50}, {78, 48}};
static const Spot HAND[] = {{40, 60}, {60, 45}, {80, 45}, {100, 60}};

extern double clockTime;
extern int failures;

void check(const char *name, bool passed);
void useDefaultSettings(void);
void restart(void);
void touch(int fingers, const Spot *spots, bool pressed);
void touchWithSameNumber(void);
void lift(void);
void hold(int fingers, const Spot *spots, int frames);
void press(int fingers, const Spot *spots, int frames);
void touchMoved(int fingers, const Spot *spots, double dx, double dy);
void slide(int fingers, const Spot *spots, double dx, double dy, int frames);
void slideOne(double x, double y, double dx, double dy);
void slidePair(double x, double y, double dx, double dy);
void spreadHand(double from, double step);
void spreadPair(void);
void tap(int fingers, const Spot *spots);
void letTimePass(double seconds);
void slideHandWithLateFinger(double dx, double dy);
void rest(int frames);
void drawLetter(void);
bool only(Action action, int times);
bool onlyRepeated(Action action, int atLeast);
bool quiet(void);
bool drew(int starts, int ends, int cancels);

void testTouches(void);
void testEdges(void);
void testDrawings(void);
