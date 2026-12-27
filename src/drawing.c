#include "touchpad.h"
#include <string.h>

#define REST_BEFORE_DRAWING 0.33
#define ACTION_DEADLINE 10
#define RESTING_POINT_DELAY 1
#define LIFTED_FINGER_DELAY 0.06

static struct {
    enum { WAITING, DRAWING, FINISHED } state;
    bool offered;
    double restingSince, start, lastPoint;
    long points;
} drawing;

static double finishedAt = -100;
static pid_t drawnIn;

void drawingReset(void) {
    memset(&drawing, 0, sizeof drawing);
}

void drawingFingersLanded(double time) {
    drawing.restingSince = time;
}

static void addPoint(const Frame *frame, double time) {
    double x = (frame->finger[0].x + frame->finger[1].x) / 2;
    double y = (frame->finger[0].y + frame->finger[1].y) / 2;
    sendDrawing(DRAWING_POINT, (double[]){time - drawing.start, x, y}, 3);
    drawing.lastPoint = time;
    drawing.points++;
}

static void finish(int message, double time) {
    if (drawing.state != DRAWING) return;
    if (message == DRAWING_END) finishedAt = time;
    sendDrawing(message, NULL, 0);
    drawing.state = FINISHED;
    const char *result = message == DRAWING_END ? "sent" : "cancelled";
    double length = drawing.lastPoint - drawing.start;
    writeLog("drawing: %ld points, %.1f s -> %s", drawing.points, length, result);
}

void drawingCancel(void) {
    finish(DRAWING_CANCEL, 0);
    drawingReset();
}

bool drawingHandles(const Frame *frame) {
    if (drawing.state == WAITING) return false;
    if (frame->count > 2 || frame->pressed) {
        finish(DRAWING_CANCEL, frame->time);
        drawing.state = WAITING;
        return false;
    }
    if (frame->count == 2 && drawing.state == DRAWING) addPoint(frame, frame->time);
    if (!frame->count) finish(DRAWING_END, frame->time);
    return true;
}

void drawingTick(const Frame *last, double time, bool mayStart) {
    if (drawing.state == DRAWING) {
        double silence = time - drawing.lastPoint;
        if (last->count == 2 && silence > RESTING_POINT_DELAY) addPoint(last, time);
        if (last->count == 1 && silence > LIFTED_FINGER_DELAY) finish(DRAWING_END, time);
        return;
    }
    bool rested = drawing.restingSince > 0 && time - drawing.restingSince >= REST_BEFORE_DRAWING;
    if (drawing.state != WAITING || drawing.offered || !mayStart || !rested) return;

    drawing.offered = true;
    if (!sendDrawing(DRAWING_START, (double[]){PAD_WIDTH, PAD_HEIGHT}, 2)) return;
    drawing.state = DRAWING;
    drawing.start = time;
    finishedAt = -100;
    drawnIn = frontApp();
    addPoint(last, time);
}

bool runRequestedAction(int number, double time, pid_t front) {
    static const Action allowed[] = {ACTION_CLOSE, ACTION_PLAY, ACTION_UNDO, ACTION_PASTE};
    const int count = sizeof allowed / sizeof *allowed;
    if (number < 1 || number > count) return false;
    if (time - finishedAt > ACTION_DEADLINE || front != drawnIn) return false;
    finishedAt = -100;
    runAction(allowed[number - 1]);
    return true;
}
