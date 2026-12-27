#include "hand.h"

static void testDrawing(void) {
    restart();
    rest(50);
    slide(2, LETTER_PAIR, 1, 1, 30);
    lift();
    letTimePass(1);
    check("drawing: rest, move, lift = one letter, nothing else",
        drew(1, 1, 0) && seen.drawing[DRAWING_POINT] > 30 && quiet() && only(ACTION_NONE, 0) &&
            !gesturesBusy());

    restart();
    rest(35);
    lift();
    check("drawing: not before a third of a second", drew(0, 0, 0));

    restart();
    rest(50);
    slide(2, LETTER_PAIR, 1, 0, 20);
    for (int i = 0; i < 4; i++) touchMoved(1, LETTER_PAIR, 20, 0);
    for (int i = 20; i < 40; i++) touchMoved(2, LETTER_PAIR, i, 0);
    bool continued = drew(1, 0, 0);
    for (int i = 40; i < 70; i++) touchMoved(1, LETTER_PAIR, i, 0);
    bool finished = drew(1, 1, 0);
    lift();
    check("drawing: a finger drops out for a moment, the last one left does not move the pointer",
        continued && finished && drew(1, 1, 0) && quiet());

    restart();
    rest(50);
    slide(2, LETTER_PAIR, 1, 0, 10);
    slide(3, HAND, 1, 0, 30);
    lift();
    check("drawing: a third finger cancels and changes desktop",
        drew(1, 0, 1) && seen.swipeAxis == SWIPE_HORIZONTAL && quiet());

    restart();
    rest(50);
    press(2, LETTER_PAIR, 2);
    hold(2, LETTER_PAIR, 1);
    lift();
    check("drawing: a press cancels and stays a right click",
        drew(1, 0, 1) && seen.clicks[RIGHT] == 1 && !seen.clicks[LEFT] && heldButton == -1);

    restart();
    rest(50);
    letTimePass(2.5);
    check("drawing: resting fingers keep it alive",
        drew(1, 0, 0) && seen.drawing[DRAWING_POINT] >= 10);
    releaseEverything();
    check("drawing: unplugging or pausing cancels", drew(1, 0, 1) && !gesturesBusy());

    restart();
    slide(2, LETTER_PAIR, 0, 1, 20);
    for (int i = 0; i < 80; i++) touchMoved(2, LETTER_PAIR, 0, 20);
    for (int i = 0; i < 20; i++) touchMoved(2, LETTER_PAIR, 0, 20 - i);
    lift();
    check(
        "drawing: a pause while scrolling is still scrolling", drew(0, 0, 0) && seen.scrolls > 20);

    restart();
    hold(2, (Spot[]){{60, 50}, {153, 90}}, 60);
    hold(2, (Spot[]){{90, 45}, {60, 95}}, 60);
    lift();
    check("drawing: a resting palm or thumb does not start it", drew(0, 0, 0));

    padGriffeIsOpen = false;
    restart();
    rest(50);
    slide(2, LETTER_PAIR, 0, 1, 30);
    lift();
    check("without PadGriffe: rest then move = scroll",
        drew(1, 0, 0) && !seen.drawing[DRAWING_POINT] && seen.scrollY > 200);
    padGriffeIsOpen = true;
}

static void testRequestedActions(void) {
    drawLetter();
    bool once = runRequestedAction(1, clockTime + 1, 1) && !runRequestedAction(1, clockTime + 1, 1);
    check("actions: a drawn letter allows one action, not two",
        once && only(ACTION_CLOSE, 1) && quiet());

    const Action expected[] = {ACTION_PLAY, ACTION_UNDO, ACTION_PASTE};
    bool all = true;
    for (int i = 0; i < 3; i++) {
        drawLetter();
        all &= runRequestedAction(i + 2, clockTime + 1, 1) && only(expected[i], 1);
    }
    check("actions: play, undo, paste", all);

    drawLetter();
    bool refused = !runRequestedAction(0, clockTime, 1) && !runRequestedAction(5, clockTime, 1) &&
        !runRequestedAction(-1, clockTime, 1);
    check("actions: unknown number refused", refused && only(ACTION_NONE, 0));

    drawLetter();
    refused = !runRequestedAction(1, clockTime + 1, 2) && !runRequestedAction(1, clockTime + 11, 1);
    check("actions: refused in another app, or too late", refused && only(ACTION_NONE, 0));

    drawLetter();
    rest(50);
    hold(3, HAND, 1);
    lift();
    check("actions: refused after a cancelled drawing",
        !runRequestedAction(1, clockTime, 1) && only(ACTION_NONE, 0));

    restart();
    slideOne(60, 50, 1, 0);
    check("actions: refused without a drawing", !runRequestedAction(4, clockTime, 1));
}

void testDrawings(void) {
    testDrawing();
    testRequestedActions();
}
