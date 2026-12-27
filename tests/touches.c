#include "hand.h"

static void testPointerAndClicks(void) {
    restart();
    slideOne(40, 50, 1, 0);
    check("one finger moves, no scroll or click",
        seen.moves > 20 && !seen.scrolls && !seen.clicks[LEFT]);

    restart();
    tap(1, ONE);
    check("tap = left click", seen.clicks[LEFT] == 1 && !seen.clicks[RIGHT]);

    restart();
    tap(2, PAIR);
    bool patient = !seen.clicks[RIGHT];
    letTimePass(0.1);
    patient &= !seen.clicks[RIGHT];
    letTimePass(0.2);
    check("two-finger tap = right click", patient && seen.clicks[RIGHT] == 1 && !seen.clicks[LEFT]);

    for (int side = 0; side < 2; side++) {
        Spot low = {side ? 130 : 30, 105};
        restart();
        touch(1, &low, false);
        touch(1, &low, true);
        touch(1, &low, false);
        lift();
        check(side ? "press lower right = one left click" : "press lower left = one left click",
            seen.clicks[LEFT] == 1 && !seen.clicks[RIGHT] && heldButton == -1);
    }

    restart();
    const Spot near[] = {{60, 50}, {80, 52}};
    hold(2, near, 7);
    press(2, near, 3);
    lift();
    check("two-finger press = one right click",
        seen.clicks[RIGHT] == 1 && !seen.clicks[LEFT] && heldButton == -1);

    restart();
    const Spot palm[] = {{60, 50}, {153, 90}};
    hold(2, palm, 7);
    press(2, palm, 3);
    lift();
    check("press with the palm on the rim = left click",
        seen.clicks[LEFT] == 1 && !seen.clicks[RIGHT]);

    restart();
    const Spot thumb[] = {{90, 45}, {60, 95}};
    hold(2, thumb, 7);
    press(2, thumb, 3);
    lift();
    check(
        "press with the thumb resting = left click", seen.clicks[LEFT] == 1 && !seen.clicks[RIGHT]);

    restart();
    hold(1, PAIR, 4);
    press(2, PAIR, 1);
    press(1, PAIR, 3);
    lift();
    check("press while a finger brushes the pad = left click",
        seen.clicks[LEFT] == 1 && !seen.clicks[RIGHT]);

    restart();
    hold(1, PAIR, 4);
    hold(2, PAIR, 1);
    hold(1, PAIR, 3);
    lift();
    letTimePass(1);
    check("tap while a finger brushes the pad = left click",
        seen.clicks[LEFT] == 1 && !seen.clicks[RIGHT]);

    restart();
    press(1, (Spot[]){{30, 105}}, 1);
    for (int i = 0; i < 20; i++) touch(2, (Spot[]){{30, 105}, {60 + i, 50}}, true);
    bool held = heldButton == LEFT;
    lift();
    check("thumb press + finger = drag, not scroll",
        held && seen.moves > 10 && !seen.scrolls && heldButton == -1);
}

static void testScrollAndZoom(void) {
    restart();
    slidePair(60, 30, 0, 1);
    check("two fingers down scroll (natural), no move or click",
        seen.scrollY > 200 && !seen.scrollX && !seen.moves && !seen.clicks[RIGHT]);
    check("flick starts inertia", inertiaRunning());
    letTimePass(5);
    check("inertia ends", !inertiaRunning() && seen.inertiaScrolls > 10);

    restart();
    slide(2, PAIR, 0, 1, 30);
    for (int i = 0; i < 10; i++) touchMoved(2, PAIR, 0, 29);
    lift();
    check("stopping before lifting gives no inertia", !inertiaRunning());

    restart();
    spreadPair();
    check("spreading two fingers zooms in, no scroll",
        seen.zoom > 0.3 && !seen.scrolls && !seen.clicks[RIGHT]);

    restart();
    for (int i = 0; i < 30; i++) touch(2, (Spot[]){{50 + i, 50}, {80, 50}}, false);
    lift();
    check("pinching with one moving finger zooms out", seen.zoom < -0.3 && !seen.scrolls);

    restart();
    for (int i = 0; i < 2; i++) {
        hold(2, PAIR, 6);
        lift();
        letTimePass(0.08);
    }
    letTimePass(1);
    check("two-finger double tap = smart zoom, no right click",
        only(ACTION_SMART_ZOOM, 1) && quiet());
}

static void testManyFingers(void) {
    restart();
    slide(3, (Spot[]){{90, 50}, {110, 48}, {130, 50}}, -1, 0, 30);
    touch(2, (Spot[]){{60, 50}, {80, 48}}, false);
    touch(2, (Spot[]){{55, 50}, {75, 48}}, false);
    touch(1, (Spot[]){{50, 50}}, false);
    touch(1, (Spot[]){{45, 50}}, false);
    lift();
    check("three fingers left = desktop swipe only",
        seen.swipeAxis == SWIPE_HORIZONTAL && seen.swipeOffset > 0.3 &&
            seen.swipePhase == PHASE_ENDED && quiet());

    restart();
    slide(3, (Spot[]){{60, 90}, {80, 88}, {100, 90}}, 0, -1, 30);
    lift();
    check("three fingers up = Mission Control swipe only",
        seen.swipeAxis == SWIPE_VERTICAL && seen.swipeOffset > 0.3 && quiet());

    restart();
    slide(3, HAND, 0, 1, 30);
    lift();
    check("three fingers down = windows of the app",
        only(ACTION_NONE, 0) && quiet() && seen.swipeAxis == SWIPE_VERTICAL &&
            seen.swipeOffset < -0.3);

    restart();
    hold(3, HAND, 8);
    hold(1, HAND, 1);
    lift();
    check("three-finger tap = middle click only",
        only(ACTION_MIDDLE_CLICK, 1) && quiet() && !seen.swipes);

    restart();
    hold(2, HAND, 1);
    hold(4, HAND, 8);
    hold(2, HAND, 1);
    lift();
    letTimePass(1);
    check(
        "four-finger tap = screenshot only", only(ACTION_SCREENSHOT, 1) && quiet() && !seen.swipes);

    restart();
    hold(3, HAND, 60);
    lift();
    check("three fingers resting do nothing", only(ACTION_NONE, 0) && quiet() && !seen.swipes);

    restart();
    slide(4, HAND, 1, 0, 40);
    lift();
    check("four fingers right = next tab, no desktop swipe",
        only(ACTION_NEXT_TAB, 2) && quiet() && !seen.swipes);

    restart();
    slide(4, HAND, -1, 0, 18);
    lift();
    check("short four fingers left = one previous tab",
        only(ACTION_PREVIOUS_TAB, 1) && quiet() && !seen.swipes);

    restart();
    slide(4, HAND, 0, 1, 40);
    lift();
    check("four fingers down = minimize once", only(ACTION_MINIMIZE, 1) && quiet() && !seen.swipes);

    restart();
    slide(4, HAND, 0, -1, 40);
    lift();
    check("four fingers up = Mission Control",
        only(ACTION_NONE, 0) && quiet() && seen.swipeAxis == SWIPE_VERTICAL &&
            seen.swipeOffset > 0.3);

    restart();
    spreadHand(30, -1);
    check("four fingers pinch in = apps",
        only(ACTION_NONE, 0) && quiet() && seen.swipeAxis == SWIPE_PINCH &&
            seen.swipeOffset > 0.4 && seen.swipePhase == PHASE_ENDED);

    restart();
    spreadHand(0, 1);
    check("four fingers spread = desktop",
        only(ACTION_NONE, 0) && quiet() && seen.swipeAxis == SWIPE_PINCH &&
            seen.swipeOffset < -0.4);

    restart();
    slideHandWithLateFinger(1, 0);
    check("fourth finger landing late still changes tab",
        onlyRepeated(ACTION_NEXT_TAB, 1) && quiet() && seen.swipeOffset == 0);

    restart();
    for (int i = 0; i < 40; i++) touchMoved(i % 3 ? 4 : 3, HAND, -i, 0);
    lift();
    check("fourth finger flickering still changes tab",
        onlyRepeated(ACTION_PREVIOUS_TAB, 1) && quiet() && !seen.swipes);

    restart();
    slideHandWithLateFinger(0, 1);
    check("fourth finger landing late still minimizes", only(ACTION_MINIMIZE, 1) && quiet());
}

void testTouches(void) {
    testPointerAndClicks();
    testScrollAndZoom();
    testManyFingers();
}
