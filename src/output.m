#import <AppKit/AppKit.h>
#include <float.h>
#include <stdarg.h>
#include <time.h>
#include "output.h"
#include "touchpad.h"

enum {
    FIELD_TYPE = 55,
    FIELD_MAGIC = 41,
    FIELD_KIND = 110,
    FIELD_ZOOM = 113,
    FIELD_SCROLL_X = 116,
    FIELD_SCROLL_Y = 119,
    FIELD_SWIPE_KIND = FIELD_SCROLL_Y,
    FIELD_SWIPE_AXIS = 123,
    FIELD_SWIPE_OFFSET = 124,
    FIELD_SPEED_X = 129,
    FIELD_SPEED_Y = 130,
    FIELD_PHASE = 132,
    FIELD_SWIPE_PHASE = 134,
    FIELD_SWIPE_BITS = 135,
    FIELD_SWIPE_KIND_AGAIN = 139,
    FIELD_SWIPE_AXIS_AGAIN = 165,
};

enum { TYPE_GESTURE = 29, TYPE_DOCK = 30 };
enum { KIND_SCROLL = 6, KIND_ZOOM = 8, KIND_SMART_ZOOM = 22, KIND_DOCK_SWIPE = 23 };

static const double GESTURE_MAGIC = 33231;

static CGEventSourceRef source;

static struct {
    int count, button;
    double time;
    CGPoint position;
} lastClick = {.count = 1, .button = -1, .time = -10};

void openOutput(void) {
    source = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
    CGEventSourceSetLocalEventsSuppressionInterval(source, 0);
}

double now(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9;
}

void writeLog(const char *format, ...) {
    va_list values;
    va_start(values, format);
    vprintf(format, values);
    va_end(values);
    putchar('\n');
}

CGPoint pointerPosition(void) {
    CGEventRef event = CGEventCreate(NULL);
    CGPoint position = CGEventGetLocation(event);
    CFRelease(event);
    return position;
}

static CGPoint keepOnScreen(CGPoint wanted, CGPoint current) {
    uint32_t found = 0;
    CGGetDisplaysWithPoint(wanted, 0, NULL, &found);
    if (found) return wanted;

    CGDirectDisplayID display = CGMainDisplayID();
    CGGetDisplaysWithPoint(current, 1, &display, &found);
    CGRect screen = CGDisplayBounds(found ? display : CGMainDisplayID());
    double x = fmin(fmax(wanted.x, CGRectGetMinX(screen)), CGRectGetMaxX(screen) - 1);
    double y = fmin(fmax(wanted.y, CGRectGetMinY(screen)), CGRectGetMaxY(screen) - 1);
    return CGPointMake(x, y);
}

void sendPointer(int dx, int dy) {
    CGPoint current = pointerPosition();
    CGPoint next = keepOnScreen(CGPointMake(current.x + dx, current.y + dy), current);
    CGEventType type = kCGEventMouseMoved;
    CGMouseButton held = heldButton == RIGHT ? kCGMouseButtonRight : kCGMouseButtonLeft;
    if (heldButton == LEFT) type = kCGEventLeftMouseDragged;
    if (heldButton == RIGHT) type = kCGEventRightMouseDragged;

    CGEventRef event = CGEventCreateMouseEvent(source, type, next, held);
    CGEventSetIntegerValueField(event, kCGMouseEventDeltaX, dx);
    CGEventSetIntegerValueField(event, kCGMouseEventDeltaY, dy);
    if (heldButton >= 0)
        CGEventSetIntegerValueField(event, kCGMouseEventClickState, lastClick.count);
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
}

static void countClick(int button, CGPoint position) {
    double time = now();
    bool samePlace =
        hypot(position.x - lastClick.position.x, position.y - lastClick.position.y) < 5;
    bool repeated = button == lastClick.button && time - lastClick.time < 0.5 && samePlace;
    lastClick.count = repeated ? lastClick.count + 1 : 1;
    lastClick.button = button;
    lastClick.time = time;
    lastClick.position = position;
}

void sendButton(int button, bool down) {
    CGPoint position = pointerPosition();
    if (down) countClick(button, position);
    CGEventType type = down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp;
    if (button == RIGHT) type = down ? kCGEventRightMouseDown : kCGEventRightMouseUp;

    CGMouseButton pressed = button == RIGHT ? kCGMouseButtonRight : kCGMouseButtonLeft;
    CGEventRef event = CGEventCreateMouseEvent(source, type, position, pressed);
    CGEventSetIntegerValueField(event, kCGMouseEventClickState, lastClick.count);
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
}

void forgetLastClick(void) {
    lastClick.time = -10;
}

static CGEventRef gestureEvent(int type, int kind) {
    CGEventRef event = CGEventCreate(NULL);
    CGEventSetDoubleValueField(event, FIELD_TYPE, type);
    if (kind) CGEventSetDoubleValueField(event, FIELD_KIND, kind);
    return event;
}

void sendScroll(int dx, int dy, int phase, int inertia) {
    CGEventRef scroll = CGEventCreateScrollWheelEvent(source, kCGScrollEventUnitPixel, 2, dy, dx);
    CGEventSetIntegerValueField(scroll, kCGScrollWheelEventIsContinuous, 1);
    CGEventSetIntegerValueField(scroll, kCGScrollWheelEventScrollPhase, phase);
    CGEventSetIntegerValueField(scroll, kCGScrollWheelEventMomentumPhase, inertia);
    CGEventSetFlags(scroll, 0);
    CGEventPost(kCGSessionEventTap, scroll);

    if (phase) {
        CGEventRef gesture = gestureEvent(TYPE_GESTURE, KIND_SCROLL);
        CGEventSetDoubleValueField(gesture, FIELD_SCROLL_X, dx ? dx : -0.0);
        CGEventSetDoubleValueField(gesture, FIELD_SCROLL_Y, dy ? dy : -0.0);
        CGEventSetIntegerValueField(gesture, FIELD_PHASE, phase);
        CGEventSetLocation(gesture, CGEventGetLocation(scroll));
        CGEventPost(kCGSessionEventTap, gesture);
        CFRelease(gesture);
    }
    CFRelease(scroll);
}

void sendSwipe(int axis, double offset, double speed, int phase) {
    float shortOffset = offset;
    int32_t bits;
    memcpy(&bits, &shortOffset, sizeof bits);
    double kind = axis * (double)FLT_TRUE_MIN;

    CGEventRef swipe = gestureEvent(TYPE_DOCK, KIND_DOCK_SWIPE);
    CGEventSetDoubleValueField(swipe, FIELD_MAGIC, GESTURE_MAGIC);
    CGEventSetDoubleValueField(swipe, FIELD_PHASE, phase);
    CGEventSetDoubleValueField(swipe, FIELD_SWIPE_PHASE, phase);
    CGEventSetDoubleValueField(swipe, FIELD_SWIPE_OFFSET, offset);
    CGEventSetIntegerValueField(swipe, FIELD_SWIPE_BITS, bits);
    CGEventSetDoubleValueField(swipe, FIELD_SWIPE_KIND, kind);
    CGEventSetDoubleValueField(swipe, FIELD_SWIPE_KIND_AGAIN, kind);
    CGEventSetDoubleValueField(swipe, FIELD_SWIPE_AXIS, axis);
    CGEventSetDoubleValueField(swipe, FIELD_SWIPE_AXIS_AGAIN, axis);
    if (phase == PHASE_ENDED) {
        CGEventSetDoubleValueField(swipe, FIELD_SPEED_X, speed);
        CGEventSetDoubleValueField(swipe, FIELD_SPEED_Y, speed);
    }

    CGEventRef companion = gestureEvent(TYPE_GESTURE, 0);
    CGEventSetDoubleValueField(companion, FIELD_MAGIC, GESTURE_MAGIC);
    CGEventPost(kCGSessionEventTap, swipe);
    CGEventPost(kCGSessionEventTap, companion);
    CFRelease(swipe);
    CFRelease(companion);
}

void sendZoom(double amount, int phase) {
    CGEventRef event = gestureEvent(TYPE_GESTURE, KIND_ZOOM);
    CGEventSetDoubleValueField(event, FIELD_PHASE, phase);
    CGEventSetDoubleValueField(event, FIELD_ZOOM, amount);
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
}

void sendSmartZoom(void) {
    CGEventRef event = gestureEvent(TYPE_GESTURE, KIND_SMART_ZOOM);
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
}

void sendMiddleClick(void) {
    CGPoint position = pointerPosition();
    for (int down = 1; down >= 0; down--) {
        CGEventType type = down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp;
        CGEventRef event = CGEventCreateMouseEvent(source, type, position, kCGMouseButtonCenter);
        CGEventSetIntegerValueField(event, kCGMouseEventClickState, 1);
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
    }
}

void sendKey(uint16_t code, uint64_t flags) {
    for (int down = 1; down >= 0; down--) {
        CGEventRef event = CGEventCreateKeyboardEvent(source, code, down);
        CGEventSetFlags(event, flags);
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
    }
}
