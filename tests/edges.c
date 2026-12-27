#include <string.h>
#include "hand.h"

static void testEdgesAndCorners(void) {
    restart();
    slideOne(152, 80, 0, -1);
    check("right edge up = volume up only", onlyRepeated(ACTION_VOLUME_UP, 5) && quiet());

    restart();
    slideOne(152, 30, 0, 1);
    check("right edge down = volume down only", onlyRepeated(ACTION_VOLUME_DOWN, 5) && quiet());

    restart();
    slideOne(4, 80, 0, -1);
    check("left edge up = brighter only", onlyRepeated(ACTION_BRIGHTER, 5) && quiet());

    restart();
    slideOne(4, 30, 0, 1);
    check("left edge down = darker only", onlyRepeated(ACTION_DARKER, 5) && quiet());

    restart();
    slideOne(152, 60, -1, 0);
    check("leaving the right edge sideways moves the pointer",
        only(ACTION_NONE, 0) && seen.moves > 10);

    restart();
    slideOne(4, 60, 1, 0);
    check("leaving the left edge sideways moves the pointer",
        only(ACTION_NONE, 0) && seen.moves > 10);

    restart();
    slideOne(120, 30, 0, 1);
    check("vertical move off the edge keeps the volume", only(ACTION_NONE, 0) && seen.moves > 10);

    restart();
    tap(1, (Spot[]){{6, 6}});
    check("top left corner tap = app, no click", only(ACTION_OPEN_APP, 1) && quiet());

    restart();
    tap(1, (Spot[]){{150, 6}});
    check("top right corner tap = mute, no click", only(ACTION_MUTE, 1) && quiet());

    restart();
    slide(2, (Spot[]){{130, 50}, {150, 50}}, -1, 0, 30);
    touch(1, (Spot[]){{100, 50}}, false);
    touch(1, (Spot[]){{95, 50}}, false);
    lift();
    check("two fingers in from the right edge = notifications only",
        only(ACTION_NOTIFICATIONS, 1) && quiet());

    restart();
    slidePair(5, 50, 1, 0);
    check(
        "two fingers in from the left edge = Spotlight only", only(ACTION_SPOTLIGHT, 1) && quiet());

    restart();
    slidePair(130, 80, 0, -1);
    check("scrolling along the right edge still scrolls",
        only(ACTION_NONE, 0) && seen.scrollY < -200);

    restart();
    slidePair(5, 80, 0, -1);
    check(
        "scrolling along the left edge still scrolls", only(ACTION_NONE, 0) && seen.scrollY < -200);

    restart();
    slidePair(110, 50, -1, 0);
    check("two fingers left away from the edge still scroll",
        only(ACTION_NONE, 0) && seen.scrollX < -200);
}

static void testSettings(void) {
    memset(settings.enabled, false, sizeof settings.enabled);
    restart();
    slide(4, HAND, 1, 0, 40);
    lift();
    slide(4, HAND, 0, 1, 40);
    lift();
    spreadHand(0, 1);
    slide(3, HAND, 1, 0, 30);
    lift();
    slide(3, HAND, 0, -1, 30);
    lift();
    tap(3, HAND);
    tap(4, HAND);
    spreadPair();
    check("gestures switched off do nothing", only(ACTION_NONE, 0) && quiet() && !seen.swipes);

    restart();
    tap(2, PAIR);
    check("without smart zoom the right click is immediate", seen.clicks[RIGHT] == 1);
    useDefaultSettings();

    settings.edgeUp[LEFT] = settings.corner[RIGHT] = settings.slideFromLeft = ACTION_NONE;
    restart();
    slideOne(4, 80, 0, -1);
    check("edge switched off moves the pointer", only(ACTION_NONE, 0) && seen.moves > 10);

    restart();
    tap(1, (Spot[]){{150, 6}});
    check("corner switched off = left click", only(ACTION_NONE, 0) && seen.clicks[LEFT] == 1);

    restart();
    slidePair(5, 50, 1, 0);
    check("left edge slide switched off scrolls", only(ACTION_NONE, 0) && seen.scrollX > 200);
    useDefaultSettings();

    settings.corner[RIGHT] = ACTION_DICTATE;
    restart();
    tap(1, (Spot[]){{152, 4}});
    check("top right corner set to Handy", only(ACTION_DICTATE, 1) && quiet());
    useDefaultSettings();
}

static void testThreeFingerDrag(void) {
    settings.threeFingerDrag = true;
    restart();
    for (int i = 0; i < 30; i++) touchMoved(i == 15 ? 2 : 3, HAND, i, i);
    bool held = heldButton == LEFT;
    touchMoved(2, HAND, 30, 30);
    touchMoved(1, HAND, 30, 30);
    lift();
    check("three-finger drag = one press held, pointer moves",
        held && seen.clicks[LEFT] == 1 && heldButton == -1 && seen.moves > 10 && !seen.swipes &&
            !seen.scrolls && !seen.clicks[RIGHT] && only(ACTION_NONE, 0));

    restart();
    slideHandWithLateFinger(1, 0);
    check("three-finger drag: a late fourth finger changes tab",
        seen.actions[ACTION_NEXT_TAB] >= 1 && heldButton == -1);

    restart();
    tap(3, HAND);
    check(
        "three-finger drag: tap is still a middle click", only(ACTION_MIDDLE_CLICK, 1) && quiet());
    useDefaultSettings();
}

void testEdges(void) {
    testEdgesAndCorners();
    testSettings();
    testThreeFingerDrag();
}
