// Full trackpad gestures on macOS for the Amazon Basics wired touchpad (248a:8278).
// SPDX-License-Identifier: MIT
// Switches the pad to Windows Precision Touchpad mode, reads the fingers and posts
// pointer, click and scroll events. Mouse mode is restored on exit; unplugging also resets it.
#import <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/i2c/IOI2CInterface.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { VID = 0x248a, PID = 0x8278, MAXC = 5, REPORT_LEN = 30 };
#define MM_PER_COUNT (155.8 / 1973.0)
#define PAD_W 155.8
#define PAD_H 115.2

// ---- settings ----
static double pointerSpeed = 1.0, scrollSpeed = 1.0;
static bool tapToClick = true, naturalScroll = true, verbose = false, dryRun = false;

typedef struct { int id; double x, y; } Contact;               // millimetres
typedef struct { Contact c[MAXC]; int n; bool button; double t; } Frame;

static double now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }
static long nMove, nScroll, nMomentum, nClick[2], nFrames, maxFingersSeen;

// ---- event output ----
static CGEventSourceRef src;
static int heldButton = -1;                                     // 0 left, 1 right
static int clickCount = 1; static double lastClickT = -10; static CGPoint lastClickP; static int lastClickB = -1;

static CGPoint cursor(void) { CGEventRef e = CGEventCreate(NULL); CGPoint p = CGEventGetLocation(e); CFRelease(e); return p; }
static bool onScreen(CGPoint p) { uint32_t n = 0; CGGetDisplaysWithPoint(p, 0, NULL, &n); return n > 0; }

static void moveBy(double dx, double dy) {
    static double rx, ry;
    rx += dx; ry += dy;
    int ix = (int)rx, iy = (int)ry;
    if (!ix && !iy) return;
    rx -= ix; ry -= iy; nMove++;
    if (dryRun) return;
    CGPoint p = cursor(), q = { p.x + ix, p.y + iy };
    if (!onScreen(q)) {                                          // slide along the screen edge
        CGDirectDisplayID d; uint32_t n = 0;
        CGGetDisplaysWithPoint(p, 1, &d, &n);
        CGRect r = CGDisplayBounds(n ? d : CGMainDisplayID());
        q.x = fmin(fmax(q.x, CGRectGetMinX(r)), CGRectGetMaxX(r) - 1);
        q.y = fmin(fmax(q.y, CGRectGetMinY(r)), CGRectGetMaxY(r) - 1);
    }
    CGEventType ty = heldButton == 0 ? kCGEventLeftMouseDragged : heldButton == 1 ? kCGEventRightMouseDragged : kCGEventMouseMoved;
    CGEventRef e = CGEventCreateMouseEvent(src, ty, q, heldButton == 1 ? kCGMouseButtonRight : kCGMouseButtonLeft);
    CGEventSetIntegerValueField(e, kCGMouseEventDeltaX, ix);
    CGEventSetIntegerValueField(e, kCGMouseEventDeltaY, iy);
    if (heldButton >= 0) CGEventSetIntegerValueField(e, kCGMouseEventClickState, clickCount);
    CGEventPost(kCGHIDEventTap, e); CFRelease(e);
}

static void button(int b, bool down) {
    if (down) {
        nClick[b]++; heldButton = b;
        if (verbose) printf("click %s\n", b ? "right" : "left");
    }
    if (!dryRun) {
        CGPoint p = cursor();
        if (down) {
            double t = now();
            bool again = b == lastClickB && t - lastClickT < 0.5 && hypot(p.x - lastClickP.x, p.y - lastClickP.y) < 5;
            clickCount = again ? clickCount + 1 : 1;
            lastClickT = t; lastClickP = p; lastClickB = b;
        }
        CGEventType ty = b ? (down ? kCGEventRightMouseDown : kCGEventRightMouseUp) : (down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp);
        CGEventRef e = CGEventCreateMouseEvent(src, ty, p, b ? kCGMouseButtonRight : kCGMouseButtonLeft);
        CGEventSetIntegerValueField(e, kCGMouseEventClickState, clickCount);
        CGEventPost(kCGHIDEventTap, e); CFRelease(e);
    }
    if (!down) heldButton = -1;
}

// ---- shortcuts ----
enum { A_NONE, A_VOLUP, A_VOLDOWN, A_MUTE, A_NEWTAB, A_SHOT, A_NEXTTAB, A_PREVTAB, A_MINIMIZE, A_SMARTZOOM, A_APP, A_LIGHTUP, A_LIGHTDOWN, A_NOTIF, A_SPOTLIGHT, A_CONTROL, A_COUNT };
static const char *actionNames[] = { "none", "volume-up", "volume-down", "mute", "middle-click", "screenshot", "next-tab", "previous-tab", "minimize", "smart-zoom", "open-app", "brighter", "darker", "notifications", "spotlight", "control-center" };

// ---- settings: written by the settings app (Settings.swift), read again each time it says they changed ----
#define PREFS CFSTR("local.amazon-touchpad")
enum { G_DESKTOPS, G_OVERVIEW, G_TABS, G_MINIMIZE, G_APPS, G_ZOOM, G_SMARTZOOM, G_MIDDLE, G_SHOT, G_NOTIF, G_COUNT };
static NSString *const gestureKeys[] = { @"desktops", @"overview", @"tabs", @"minimize", @"apps", @"zoom", @"smartZoom", @"middleClick", @"screenshot", @"notifications" };
static bool on[G_COUNT] = { [0 ... G_COUNT - 1] = true }, threeDrag;     // threeDrag: three fingers drag instead of changing desktop
static int edgeUp[2] = { A_LIGHTUP, A_VOLUP }, edgeDown[2] = { A_LIGHTDOWN, A_VOLDOWN }, cornerAct[2] = { A_APP, A_MUTE };   // left, right
static int slideLeft = A_SPOTLIGHT;      // two fingers in from the left edge
static int actionNamed(NSString *name) { for (int a = 1; a < A_COUNT; a++) if ([name isEqual:@(actionNames[a])]) return a; return A_NONE; }
static NSString *cornerApp = @"/System/Applications/Launchpad.app";

static id pref(NSString *k, Class type) { id v = CFBridgingRelease(CFPreferencesCopyAppValue((__bridge CFStringRef)k, PREFS)); return [v isKindOfClass:type] ? v : nil; }
static double number(NSString *k, double missing) { NSNumber *v = pref(k, NSNumber.class); return v ? v.doubleValue : missing; }
static void loadSettings(void) {
    CFPreferencesAppSynchronize(PREFS);
    pointerSpeed = fmin(fmax(number(@"pointer", 1), 0.25), 4); scrollSpeed = fmin(fmax(number(@"scroll", 1), 0.25), 4);
    tapToClick = number(@"tap", 1); threeDrag = number(@"threeFingerDrag", 0);
    for (int i = 0; i < G_COUNT; i++) on[i] = number(gestureKeys[i], 1);
    for (int i = 0; i < 2; i++) {
        NSString *edge = pref(i ? @"edgeRight" : @"edgeLeft", NSString.class) ?: (i ? @"volume" : @"brightness");
        bool volume = [edge isEqual:@"volume"], bright = [edge isEqual:@"brightness"];
        edgeUp[i] = volume ? A_VOLUP : bright ? A_LIGHTUP : A_NONE; edgeDown[i] = volume ? A_VOLDOWN : bright ? A_LIGHTDOWN : A_NONE;
        cornerAct[i] = actionNamed(pref(i ? @"cornerRight" : @"cornerLeft", NSString.class) ?: (i ? @"mute" : @"open-app"));
    }
    slideLeft = actionNamed(pref(@"slideLeft", NSString.class) ?: @"spotlight");
    cornerApp = pref(@"cornerApp", NSString.class) ?: @"/System/Applications/Launchpad.app";
}
static void setStatus(CFStringRef s) { CFPreferencesSetAppValue(CFSTR("status"), s, PREFS); CFPreferencesAppSynchronize(PREFS); }

static long nAct[A_COUNT];
static void key(CGKeyCode k, CGEventFlags fl) {
    for (int d = 1; d >= 0; d--) { CGEventRef e = CGEventCreateKeyboardEvent(src, k, d); CGEventSetFlags(e, fl); CGEventPost(kCGHIDEventTap, e); CFRelease(e); }
}
static void mediaKey(int k) {                                    // 0 up, 1 down, 7 mute: same keys as a Mac keyboard
    for (int d = 1; d >= 0; d--) {
        NSEvent *e = [NSEvent otherEventWithType:NSEventTypeSystemDefined location:NSZeroPoint modifierFlags:d ? 0xa00 : 0xb00 timestamp:0 windowNumber:0 context:nil subtype:8 data1:(k << 16) | ((d ? 0xa : 0xb) << 8) data2:-1];
        CGEventPost(kCGHIDEventTap, e.CGEvent);
    }
}
// ---- monitor brightness, over the video cable (DDC/CI) ----
extern void CGSServiceForDisplayNumber(CGDirectDisplayID, io_service_t *);
@protocol OSD
+ (id)sharedManager;
- (void)showImage:(long long)i onDisplayID:(unsigned)d priority:(unsigned)p msecUntilFade:(unsigned)ms filledChiclets:(unsigned)f totalChiclets:(unsigned)t locked:(BOOL)l;
@end
static void ddcSend(IOI2CConnectRef c, uint8_t *s, int n) {
    s[n - 1] = 0x6e; for (int i = 0; i < n - 1; i++) s[n - 1] ^= s[i];
    IOI2CRequest r = { 0 }; r.sendAddress = 0x6e; r.sendTransactionType = kIOI2CSimpleTransactionType; r.sendBuffer = (vm_address_t)s; r.sendBytes = n;
    IOI2CSendRequest(c, 0, &r);
}
static bool ddcRead(IOI2CConnectRef c, int *level, int *max) {
    for (int t = 0; t < 5; t++) {
        uint8_t s[5] = { 0x51, 0x82, 1, 0x10 }, b[12] = { 0 }; ddcSend(c, s, 5); usleep(40000 + t * 20000);
        IOI2CRequest r = { 0 }; r.replyAddress = 0x6f; r.replyTransactionType = kIOI2CSimpleTransactionType; r.replyBuffer = (vm_address_t)b; r.replyBytes = 11;
        IOI2CSendRequest(c, 0, &r);
        uint8_t sum = 0x50; for (int i = 0; i < 10; i++) sum ^= b[i];
        if (b[2] == 2 && b[4] == 0x10 && sum == b[10]) { *max = b[6] << 8 | b[7]; *level = b[8] << 8 | b[9]; return *max > 0; }
    }
    return false;
}
static int lightPending;                                         // steps asked for, not applied yet; used on the light queue only
static void light(int dir) {                                     // one step of 5 % on the screen under the pointer
    static dispatch_queue_t q; if (!q) q = dispatch_queue_create("light", NULL);
    CGDirectDisplayID d = 0; uint32_t n = 0; CGGetDisplaysWithPoint(cursor(), 1, &d, &n); if (!n) d = CGMainDisplayID();
    static _Atomic int waiting; waiting += dir;
    dispatch_async(q, ^{ @autoreleasepool {
        static CGDirectDisplayID last; static int level, max; static double lastT = -10;
        lightPending = atomic_exchange(&waiting, 0); if (!lightPending) return;
        io_service_t fb = 0, bus = 0; IOI2CConnectRef c = NULL; CGSServiceForDisplayNumber(d, &fb);
        if (!fb || IOFBCopyI2CInterfaceForBus(fb, 0, &bus) || IOI2CInterfaceOpen(bus, 0, &c)) { puts("brightness: no access to this screen"); if (bus) IOObjectRelease(bus); return; }
        bool ok = d == last && now() - lastT < 2;                // read again after a pause: the screen has its own buttons
        if (!ok && !(ok = ddcRead(c, &level, &max))) puts("brightness: the screen does not answer");
        if (ok) {
            level = (int)fmin(fmax(level + lightPending * max / 20.0, 0), max); last = d; lastT = now();
            uint8_t s[7] = { 0x51, 0x84, 3, 0x10, level >> 8, level & 255 }; ddcSend(c, s, 7);
            static Class osd; if (!osd) { dlopen("/System/Library/PrivateFrameworks/OSD.framework/OSD", RTLD_LAZY); osd = NSClassFromString(@"OSDManager"); }
            if ([osd instancesRespondToSelector:@selector(showImage:onDisplayID:priority:msecUntilFade:filledChiclets:totalChiclets:locked:)])
                [[(id)osd sharedManager] showImage:1 onDisplayID:d priority:0x1f4 msecUntilFade:1000 filledChiclets:level * 16 / max totalChiclets:16 locked:NO];
            if (verbose) printf("brightness %d/%d\n", level, max);
            usleep(50000);
        }
        IOI2CInterfaceClose(c, 0); IOObjectRelease(bus);
    } });
}

static void act(int a) {
    nAct[a]++; if (verbose) printf("action %s\n", actionNames[a]);
    if (dryRun) return;
    @autoreleasepool { switch (a) {
        case A_VOLUP: mediaKey(0); break;
        case A_VOLDOWN: mediaKey(1); break;
        case A_MUTE: mediaKey(7); break;
        case A_LIGHTUP: light(1); break;
        case A_LIGHTDOWN: light(-1); break;
        case A_NOTIF: key(45, kCGEventFlagMaskSecondaryFn); break;   // Globe + N
        case A_CONTROL: key(8, kCGEventFlagMaskSecondaryFn); break;  // Globe + C
        case A_SPOTLIGHT: key(49, kCGEventFlagMaskCommand); break;
        case A_SHOT: key(21, kCGEventFlagMaskCommand | kCGEventFlagMaskShift); break;
        case A_NEXTTAB: key(48, kCGEventFlagMaskControl); break;
        case A_PREVTAB: key(48, kCGEventFlagMaskControl | kCGEventFlagMaskShift); break;
        case A_NEWTAB: for (int d = 1; d >= 0; d--) {
            CGEventRef e = CGEventCreateMouseEvent(src, d ? kCGEventOtherMouseDown : kCGEventOtherMouseUp, cursor(), kCGMouseButtonCenter);
            CGEventSetIntegerValueField(e, kCGMouseEventClickState, 1); CGEventPost(kCGHIDEventTap, e); CFRelease(e); } break;
        case A_SMARTZOOM: { CGEventRef e = CGEventCreate(NULL); CGEventSetDoubleValueField(e, 55, 29); CGEventSetDoubleValueField(e, 110, 22); CGEventPost(kCGHIDEventTap, e); CFRelease(e); } break;
        case A_MINIMIZE: {
            pid_t pid = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier; if (!pid) break;
            AXUIElementRef app = AXUIElementCreateApplication(pid); AXUIElementSetMessagingTimeout(app, 0.5); CFTypeRef w = NULL;
            if (!AXUIElementCopyAttributeValue(app, kAXFocusedWindowAttribute, &w) && w) { AXUIElementSetAttributeValue(w, kAXMinimizedAttribute, kCFBooleanTrue); CFRelease(w); }
            CFRelease(app); } break;
        case A_APP: [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:cornerApp]]; break;
    } }
}

static double sumScrollY, sumScrollX;
static void scroll(double dx, double dy, int phase, int momentum) {
    static double rx, ry;
    if (phase == 1) rx = ry = 0;
    rx += dx; ry += dy;
    int ix = (int)rx, iy = (int)ry; rx -= ix; ry -= iy;
    if (!ix && !iy && (phase == 2 || momentum == 2)) return;
    if (momentum) nMomentum++; else nScroll++;
    sumScrollX += ix; sumScrollY += iy;
    if (dryRun) return;
    CGEventRef e = CGEventCreateScrollWheelEvent(src, kCGScrollEventUnitPixel, 2, iy, ix);
    CGEventSetIntegerValueField(e, kCGScrollWheelEventIsContinuous, 1);
    CGEventSetIntegerValueField(e, kCGScrollWheelEventScrollPhase, phase);
    CGEventSetIntegerValueField(e, kCGScrollWheelEventMomentumPhase, momentum);
    CGEventSetFlags(e, 0);                                       // Option held for scrolling must not reach the app
    CGEventPost(kCGSessionEventTap, e);
    if (phase) {                                                 // companion gesture event: lets apps slide between pages
        CGEventRef h = CGEventCreate(NULL);
        CGEventSetDoubleValueField(h, 55, 29); CGEventSetDoubleValueField(h, 110, 6);
        CGEventSetDoubleValueField(h, 116, ix ? ix : -0.0); CGEventSetDoubleValueField(h, 119, iy ? iy : -0.0);
        CGEventSetIntegerValueField(h, 132, phase); CGEventSetLocation(h, CGEventGetLocation(e));
        CGEventPost(kCGSessionEventTap, h); CFRelease(h);
    }
    CFRelease(e);
}

// ---- system gestures: the same events a real trackpad produces, so Spaces and Mission Control follow the fingers ----
static long nSwipe, nZoom; static double lastSwipeOfs; static int lastSwipeAxis;
static void swipeEvent(int axis, double ofs, double speed, int phase) {          // axis 1 horizontal, 2 vertical, 3 pinch; phase 1 begin 2 change 4 end
    nSwipe++; lastSwipeOfs = ofs; lastSwipeAxis = axis;
    if (dryRun) return;
    CGEventRef a = CGEventCreate(NULL), b = CGEventCreate(NULL);
    float f = ofs; int32_t bits; memcpy(&bits, &f, 4);
    double kind = axis * 1.401298464324817e-45;                  // the axis number read as a float
    CGEventSetDoubleValueField(a, 55, 29); CGEventSetDoubleValueField(a, 41, 33231);
    CGEventSetDoubleValueField(b, 55, 30); CGEventSetDoubleValueField(b, 110, 23);
    CGEventSetDoubleValueField(b, 132, phase); CGEventSetDoubleValueField(b, 134, phase);
    CGEventSetDoubleValueField(b, 124, ofs); CGEventSetIntegerValueField(b, 135, bits);
    CGEventSetDoubleValueField(b, 41, 33231);
    CGEventSetDoubleValueField(b, 119, kind); CGEventSetDoubleValueField(b, 139, kind);
    CGEventSetDoubleValueField(b, 123, axis); CGEventSetDoubleValueField(b, 165, axis);
    if (phase == 4) { CGEventSetDoubleValueField(b, 129, speed); CGEventSetDoubleValueField(b, 130, speed); }
    CGEventPost(kCGSessionEventTap, b); CGEventPost(kCGSessionEventTap, a); CFRelease(a); CFRelease(b);
}
static double sumZoom;
static void zoomEvent(double m, int phase) {
    nZoom++; sumZoom += m;
    if (dryRun) return;
    CGEventRef e = CGEventCreate(NULL);
    CGEventSetDoubleValueField(e, 55, 29); CGEventSetDoubleValueField(e, 110, 8);
    CGEventSetDoubleValueField(e, 132, phase); CGEventSetDoubleValueField(e, 113, m);
    CGEventPost(kCGHIDEventTap, e); CFRelease(e);
}

// ---- inertia after a flick ----
static double mvx, mvy, mT; static int mState;                  // 0 off, 1 first, 2 running
static void momentumStop(void) { if (mState == 2) scroll(0, 0, 0, 3); mState = 0; }
static void momentumStart(double vx, double vy) { if (hypot(vx, vy) < 120) return; mvx = vx; mvy = vy; mT = now(); mState = 1; }
static void momentumTick(double t) {
    if (!mState) return;
    double dt = fmin(t - mT, 0.05); mT = t;
    scroll(mvx * dt, mvy * dt, 0, mState); mState = 2;
    double k = exp(-dt / 0.325); mvx *= k; mvy *= k;
    if (hypot(mvx, mvy) < 15) momentumStop();
}

// ---- gestures ----
static Frame prev;
static struct { bool active, scrolling, moved, clicked; int maxN, lock; double t0, travel[8], ax, ay, vx, vy, lastMove, scrollEnd, pressTravel;
    bool multi, zooming; int axis; double mx, my, ofs, ov, d0, dist;
    int fingers, side, edge; bool tabs, done, drag; int inward; double dragT, pairT, grow, land, axisT, x0, y0, ey, step; } g;
#define SWIPE_MM 55.0                                            // finger travel for one full desktop
static void gestureEnd(void) {
    if (g.drag) { g.drag = false; button(0, false); lastClickT = -10; }   // never half of a double click
    if (g.axis) { swipeEvent(g.axis, g.ofs, g.ov, 4); g.axis = 0; }
    if (g.zooming) { zoomEvent(0, 4); g.zooming = false; }
}

#define EDGE_MM 8.0                                              // side strips: volume on the right, brightness on the left
#define VOL_MM 5.0                                               // travel per volume step
#define TAB_MM 22.0                                              // travel per tab
#define CORNER_MM 14.0
#define DOUBLE_TAP 0.25
static double pendingRight = -1;                                 // a right click waits: a second tap turns it into smart zoom
static void rightFlush(void) { if (pendingRight < 0) return; pendingRight = -1; if (!dryRun) puts("right click: two-finger tap"); button(1, true); button(1, false); }
static void tapTick(double t) {
    if (pendingRight < 0 || t - pendingRight < DOUBLE_TAP) return;
    if (g.active && !g.moved && t - g.t0 < 0.22) return;         // maybe the second tap
    rightFlush();
}
static double spreadOf(const Contact *c, int n) {                 // mean distance to the middle of the fingers
    double cx = 0, cy = 0, s = 0; for (int i = 0; i < n; i++) { cx += c[i].x / n; cy += c[i].y / n; }
    for (int i = 0; i < n; i++) s += hypot(c[i].x - cx, c[i].y - cy) / n;
    return s;
}
static void multiEnd(void) {                                     // one line per gesture in the log: shows what the fingers really did
    if (g.fingers && (g.axis || g.tabs || g.done || hypot(g.mx, g.my) > 2 || fabs(g.grow) > 2))
        if (!dryRun) printf("gesture: %d fingers, right %.0f down %.0f spread %.0f mm -> %s\n", g.fingers, g.mx, g.my, g.grow,
            g.axis == 1 ? "desktop" : g.axis == 2 ? "vertical" : g.axis == 3 ? "pinch" : g.drag ? "drag" : g.tabs ? "tabs" : g.done ? "minimize" : "nothing");
    gestureEnd(); g.fingers = 0; g.tabs = g.done = false; g.mx = g.my = g.grow = 0;
}

static void scrollEnd(double t, bool inertia) {
    if (!g.scrolling) return;
    scroll(0, 0, 4, 0); g.scrolling = false; g.scrollEnd = t;
    if (inertia && t - g.lastMove < 0.05) momentumStart(g.vx, g.vy);
}

// Two fingers side by side, like a hand does it: not a thumb, a palm or a finger resting elsewhere.
static bool pairOf(const Frame *f) {
    if (f->n != 2) return false;
    double dx = fabs(f->c[0].x - f->c[1].x), dy = fabs(f->c[0].y - f->c[1].y);
    for (int i = 0; i < 2; i++) if (f->c[i].x < 5 || f->c[i].x > PAD_W - 5 || f->c[i].y > PAD_H - 4) return false;   // palm on the rim
    return hypot(dx, dy) < 60 && dy < 30;
}
static int pickButton(const Frame *f) { return pairOf(f) && g.pairT > 0.03; }   // one finger is always a left click, wherever it is

static void handle(const Frame *f) {
    nFrames++; if (f->n > maxFingersSeen) maxFingersSeen = f->n;
    double dt = f->t - prev.t; if (dt <= 0.0005 || dt > 0.1) dt = 0.008;
    if (f->n && !g.active) { momentumStop(); memset(&g, 0, sizeof g); g.active = true; g.t0 = f->t; g.scrollEnd = -1; g.x0 = f->c[0].x; g.y0 = g.ey = f->c[0].y; g.side = g.x0 > PAD_W - EDGE_MM ? 1 : g.x0 < EDGE_MM ? -1 : 0; g.edge = f->n == 1 && g.side && edgeUp[g.side > 0]; }
    if (f->n > g.maxN) g.maxN = f->n;

    double sx = 0, sy = 0, bx = 0, by = 0, best = -1; int m = 0; Contact was[MAXC], is[MAXC];
    for (int i = 0; i < f->n; i++) for (int j = 0; j < prev.n; j++) if (f->c[i].id == prev.c[j].id) {
        double dx = f->c[i].x - prev.c[j].x, dy = f->c[i].y - prev.c[j].y, d = hypot(dx, dy);
        if (d > 25) continue;                                    // a jump, not a movement
        sx += dx; sy += dy; was[m] = prev.c[j]; is[m] = f->c[i]; m++; g.travel[f->c[i].id & 7] += d;
        if (g.travel[f->c[i].id & 7] > 2.0) g.moved = true;
        if (d > best) { best = d; bx = dx; by = dy; }
    }

    if (pairOf(f) && prev.n == 2) g.pairT += dt;
    if (f->button && !prev.button) {
        if (g.drag) gestureEnd();
        scrollEnd(f->t, false); momentumStop(); g.clicked = true; g.pressTravel = 0; int b = pickButton(f); if (b && !dryRun) printf("right click: two-finger press, %.0f mm apart\n", hypot(f->c[0].x - f->c[1].x, f->c[0].y - f->c[1].y)); button(b, true);
    } else if (!f->button && prev.button && heldButton >= 0) button(heldButton, false);

    if (f->n >= 3 && !f->button) {                               // three or four fingers: desktops, Mission Control
        if (!g.multi) { scrollEnd(f->t, false); if (g.zooming) gestureEnd(); g.multi = true; g.edge = 0; }
        if (!g.fingers) { g.mx = g.my = g.grow = 0; g.axis = 0; }
        if (f->n > g.fingers) {                                  // the most fingers seen counts: one may land late or drop out for a moment
            bool late = g.axis && g.fingers == 3 && f->t - g.axisT < 0.35 && !(g.axis == 2 && g.my < 0);
            if (late) { swipeEvent(g.axis, 0, 0, 4); g.axis = 0; }   // started as three fingers: take it back
            if (g.drag && f->t - g.axisT < 0.2) gestureEnd();     // four fingers after all; later it is only a thumb
            g.fingers = f->n; g.land = f->t;
        }
        if (g.drag) g.dragT = f->t;
        if (m >= 2 && !g.done) {
            double dx = sx / m, dy = sy / m, dr = spreadOf(is, m) - spreadOf(was, m); g.mx += dx; g.my += dy; g.grow += dr;
            double slide = hypot(g.mx, g.my), grow = fabs(g.grow); bool four = g.fingers >= 4;
            if (!g.axis && !g.tabs && !g.drag && f->t - g.land > (four ? 0.015 : 0.045)) {
                if (four && grow > 5 && grow > slide) { if (on[G_APPS]) { g.axis = 3; g.ofs = copysign(0.02, -g.grow); } }
                else if (slide > (four ? 5 : 3) && slide > grow) {
                    bool hor = fabs(g.mx) > fabs(g.my); g.moved = true;
                    if (!four && threeDrag) { g.drag = true; g.axisT = g.dragT = f->t; lastClickT = -10; button(0, true); }
                    else if (four && hor) { if (on[G_TABS]) { g.tabs = true; g.step = copysign(TAB_MM * 0.6, g.mx) - dx; } }
                    else if (four && g.my > 0) { if (on[G_MINIMIZE] && g.my > 12) { g.done = true; act(A_MINIMIZE); } }
                    else if (on[hor ? G_DESKTOPS : G_OVERVIEW]) { g.axis = hor ? 1 : 2; g.ofs = copysign(0.02, (hor ? -g.mx : -g.my) * (naturalScroll || !hor ? 1 : -1)); }
                }
                if (g.axis) { g.ov = 0; g.axisT = f->t; g.moved = true; swipeEvent(g.axis, g.ofs, 0, 1); }
            } else if (g.axis) {
                double d = g.axis == 3 ? -dr / 22 : (g.axis == 1 ? -dx : -dy) / SWIPE_MM * (naturalScroll || g.axis == 2 ? 1 : -1);
                g.ofs += d; g.ov += 0.4 * (d / dt - g.ov); if (d != 0) swipeEvent(g.axis, g.ofs, 0, 2);
            }
            if (g.drag) { double gain = pointerSpeed * (6 + 14 * fmin(hypot(dx, dy) / dt / 350, 1)); moveBy(dx * gain, dy * gain); }
            if (g.tabs) {
                g.step += dx;
                if (fabs(g.step) >= TAB_MM) { act(g.step > 0 ? A_NEXTTAB : A_PREVTAB); g.step -= copysign(TAB_MM, g.step); }
            }
        }
    } else if (g.multi && !f->button) {                          // fingers leaving after a gesture: no stray scroll or move
        if (!g.drag || !f->n || f->t - g.dragT > 0.1) multiEnd();   // a finger may drop out for a moment while dragging
    } else if (f->button) {                                      // dragging: follow the moving finger
        g.pressTravel += best > 0 ? best : 0;
        if (best > 0 && g.pressTravel > 1.0) { double gain = pointerSpeed * (6 + 14 * fmin(best / dt / 350, 1)); moveBy(bx * gain, by * gain); }
    } else if (f->n == 2) {
        g.edge = 0;
        if (prev.n < 2) g.inward = on[G_NOTIF] && fmax(f->c[0].x, f->c[1].x) > PAD_W - 10 ? -1 : slideLeft && fmin(f->c[0].x, f->c[1].x) < 10 ? 1 : 0;
        if (m == 2) {
            double dx = sx / 2, dy = sy / 2; g.ax += dx; g.ay += dy;
            if (g.inward && (g.ax * g.inward < -1 || (fabs(g.ay) > 1.5 && fabs(g.ay) > fabs(g.ax)))) g.inward = 0;   // an ordinary scroll near the edge
            if (g.inward) { if (g.ax * g.inward > 8) { act(g.inward < 0 ? A_NOTIF : slideLeft); g.inward = 0; g.multi = g.moved = true; } prev = *f; return; }
            double D = hypot(f->c[0].x - f->c[1].x, f->c[0].y - f->c[1].y); if (g.d0 == 0) g.d0 = g.dist = hypot(prev.c[0].x - prev.c[1].x, prev.c[0].y - prev.c[1].y);
            double spread = fabs(D - g.d0), slide = hypot(g.ax, g.ay);
            if (on[G_ZOOM] && !g.scrolling && !g.zooming && spread > 3 && spread > 1.5 * slide) { g.zooming = g.moved = true; g.dist = D; zoomEvent(0, 1); }
            if (g.zooming) { if (D != g.dist) zoomEvent((D - g.dist) / 45, 2); g.dist = D; }
            bool start = !g.scrolling && !g.zooming && slide > 0.8 && spread < 1.5 * slide;
            if (start) { g.scrolling = true; g.vx = g.vy = 0; g.lock = fabs(g.ay) > 2 * fabs(g.ax) ? 1 : fabs(g.ax) > 2 * fabs(g.ay) ? 2 : 0; }
            if (g.scrolling) {
                if (g.lock == 1) dx = 0;
                if (g.lock == 2) dy = 0;
                double sp = hypot(dx, dy) / dt, gain = scrollSpeed * (naturalScroll ? 1 : -1) * (9 + 16 * fmin(sp / 400, 1));
                if (sp > 0) g.lastMove = f->t;
                g.vx += 0.35 * (dx * gain / dt - g.vx); g.vy += 0.35 * (dy * gain / dt - g.vy);
                scroll(dx * gain, dy * gain, start ? 1 : 2, 0);
            }
        }
    } else {
        scrollEnd(f->t, true);
        if (g.zooming) { gestureEnd(); g.scrollEnd = f->t; }
        g.ax = g.ay = g.d0 = 0;
        bool settling = g.scrollEnd > 0 && f->t - g.scrollEnd < 0.15; // last finger leaving after a scroll
        if (f->n == 1 && m == 1 && g.edge) {                     // right edge volume, left edge brightness, unless the finger leaves sideways
            int up_ = edgeUp[g.side > 0], down_ = edgeDown[g.side > 0]; g.mx += sx; g.my += sy;
            if (g.edge == 1 && fabs(g.mx) > 3 && fabs(g.mx) > fabs(g.my)) g.edge = 0;
            else if (g.edge == 1 && fabs(g.my) > 3) { g.edge = 2; g.moved = true; g.ey = f->c[0].y; act(g.my < 0 ? up_ : down_); }
            else if (g.edge == 2) while (fabs(f->c[0].y - g.ey) >= VOL_MM) { bool up = f->c[0].y < g.ey; act(up ? up_ : down_); g.ey += up ? -VOL_MM : VOL_MM; }
        } else if (f->n == 1 && m == 1 && !settling && g.travel[f->c[0].id & 7] > 0.5) {
            if (mState) momentumStop();
            rightFlush();
            double gain = pointerSpeed * (6 + 14 * fmin(best / dt / 350, 1));
            moveBy(bx * gain, by * gain);
        }
    }

    if (!f->n && g.active) {
        multiEnd();
        if (tapToClick && !g.moved && !g.clicked && f->t - g.t0 < 0.22) {
            if (g.maxN == 2 && g.pairT < 0.02) g.maxN = 1;       // a second finger only brushed the pad
            int corner = g.y0 >= CORNER_MM ? A_NONE : g.x0 < CORNER_MM ? cornerAct[0] : g.x0 > PAD_W - CORNER_MM ? cornerAct[1] : A_NONE;
            if (g.maxN == 2 && pendingRight >= 0) { pendingRight = -1; act(A_SMARTZOOM); }
            else {
                rightFlush();
                if (g.maxN == 2) { pendingRight = f->t; if (!on[G_SMARTZOOM]) rightFlush(); }   // no double tap to wait for
                else if (g.maxN == 3) { if (on[G_MIDDLE]) act(A_NEWTAB); }
                else if (g.maxN >= 4) { if (on[G_SHOT]) act(A_SHOT); }
                else if (corner) act(corner);
                else { button(0, true); button(0, false); }
            }
        }
        g.active = false;
    }
    prev = *f;
}

// ---- fallback: pad left in mouse mode, hold right button or Option and slide to scroll ----
#define LATCH 0.6                                                // keep scrolling this long after the last movement
static bool mouseMode; static uint8_t mBtn; static bool mScrolled, mLatched; static double mTravel, mLast; static long mRep;
static void mouseTick(double t) {
    if (mBtn & 2) return;
    if (g.scrolling && t - g.lastMove > 0.04) {                  // finger lifted or stopped
        scroll(0, 0, 4, 0); g.scrolling = false; momentumStart(g.vx, g.vy);
    }
    if (mLatched && t - g.lastMove > LATCH) mLatched = false;
}
static void mouseReport(const uint8_t *r, CFIndex len, double t, bool option) {
    if (len < 3) return;
    uint8_t b = r[0] & 3; double dx = (int8_t)r[1], dy = (int8_t)r[2], d = hypot(dx, dy);
    double dt = fmin(fmax(t - mLast, 0.004), 0.03); mLast = t; mRep++;
    if ((b & 2) && !(mBtn & 2)) { momentumStop(); mScrolled = false; mTravel = 0; }
    if ((b & 1) && !(mBtn & 1)) { mLatched = false; scrollEnd(t, false); momentumStop(); button(0, true); }
    if (!(b & 1) && (mBtn & 1) && heldButton == 0) button(0, false);
    bool right = b & 2, want = !(b & 1) && (right || option || mLatched);
    if (want && d > 0) {
        mTravel += d;
        if (!right || mScrolled || mTravel > 6) {
            bool start = !g.scrolling;
            if (start) { momentumStop(); g.scrolling = true; g.vx = g.vy = 0; }
            if (right) mScrolled = mLatched = true;
            if (fabs(dy) > 2 * fabs(dx)) dx = 0; else if (fabs(dx) > 2 * fabs(dy)) dy = 0;
            double k = scrollSpeed * (naturalScroll ? 1 : -1) * (1.5 + 2.5 * fmin(d / dt / 2500, 1));
            g.lastMove = t; g.vx += 0.35 * (dx * k / dt - g.vx); g.vy += 0.35 * (dy * k / dt - g.vy);
            scroll(dx * k, dy * k, start ? 1 : 2, 0);
        }
    } else if (!want) {
        scrollEnd(t, true);
        if (d > 0) { double k = pointerSpeed * (1.0 + 1.5 * fmin(d / dt / 2500, 1)); moveBy(dx * k, dy * k); }
    }
    if (!(b & 2) && (mBtn & 2) && !mScrolled) { button(1, true); button(1, false); }
    if (verbose && !dryRun && mRep % 100 == 0) printf("reports=%ld move=%ld scroll=%ld right=%d option=%d\n", mRep, nMove, nScroll, right, option);
    mBtn = b;
}

static bool parse(const uint8_t *r, CFIndex len, double t, Frame *f) {
    static bool confidenceUsed;
    if (len < REPORT_LEN || r[0] != 4) return false;
    memset(f, 0, sizeof *f); f->t = t; f->button = r[29] & 1;
    for (int i = 0; i < MAXC; i++) {
        const uint8_t *c = r + 1 + i * 5;
        bool conf = c[0] & 1, tip = c[0] & 2; if (conf) confidenceUsed = true;
        if (!tip || (confidenceUsed && !conf)) continue;         // lifted, or a palm
        f->c[f->n++] = (Contact){ (c[0] >> 2) & 7, (c[1] | c[2] << 8) * MM_PER_COUNT, (c[3] | c[4] << 8) * MM_PER_COUNT };
    }
    return true;
}

// ---- device ----
static IOHIDManagerRef mgr; static IOHIDDeviceRef pad; static double lastModeSet = -10; static bool paused;   // paused: the pad is a plain mouse, driven by macOS
static uint8_t bufs[2][257];
static int prop(IOHIDDeviceRef d, CFStringRef k) { int v = 0; CFTypeRef r = IOHIDDeviceGetProperty(d, k); if (r) CFNumberGetValue(r, kCFNumberIntType, &v); return v; }

static void setMode(uint8_t mode) {
    if (!pad) return;
    uint8_t a[2] = { 3, mode }, b[2] = { 5, 3 };
    IOReturn r1 = IOHIDDeviceSetReport(pad, kIOHIDReportTypeFeature, 3, a, 2);
    IOReturn r2 = mode == 3 ? IOHIDDeviceSetReport(pad, kIOHIDReportTypeFeature, 5, b, 2) : 0;
    lastModeSet = now();
    printf("mode %s: 0x%x 0x%x\n", mode == 3 ? "touchpad" : "mouse", r1, r2);
}
// Same order as Windows on plug-in: read capabilities and certificate, then choose the mode.
static void handshake(void) {
    uint8_t b[257]; CFIndex l = 2;
    IOReturn r1 = IOHIDDeviceGetReport(pad, kIOHIDReportTypeFeature, 9, b, &l); l = sizeof b;
    IOReturn r2 = IOHIDDeviceGetReport(pad, kIOHIDReportTypeFeature, 1, b, &l);
    printf("handshake: caps 0x%x certificate 0x%x\n", r1, r2);
    setMode(paused ? 0 : 3);
}
static void letGo(void) {                                        // end whatever the fingers were doing
    momentumStop(); gestureEnd(); scrollEnd(0, false); if (heldButton >= 0) button(heldButton, false);
    memset(&prev, 0, sizeof prev); memset(&g, 0, sizeof g); pendingRight = -1;
}
static void showStatus(void) { setStatus(!pad ? CFSTR("unplugged") : paused ? CFSTR("paused") : CFSTR("running")); }
static void settingsChanged(CFNotificationCenterRef c, void *o, CFNotificationName n, const void *s, CFDictionaryRef i) {
    loadSettings(); bool p = number(@"paused", 0); if (p == paused) return;
    paused = p; letGo(); setMode(paused ? 0 : 3); showStatus();
}
static long nMouse; static bool noRetry;
static void onTouch(void *c, IOReturn r, void *s, IOHIDReportType ty, uint32_t id, uint8_t *rep, CFIndex len) {
    static int shown; Frame f;
    if (verbose && shown < 3) { shown++; printf("raw len=%ld:", len); for (int i = 0; i < len && i < 32; i++) printf(" %02x", rep[i]); puts(""); }
    if (parse(rep, len, now(), &f)) handle(&f);
}
static void onMouse(void *c, IOReturn r, void *s, IOHIDReportType ty, uint32_t id, uint8_t *rep, CFIndex len) {
    if (mouseMode) { mouseReport(rep, len, now(), CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) & kCGEventFlagMaskAlternate); return; }
    if (paused) return;
    if (++nMouse == 1 || nMouse % 200 == 0) printf("still in mouse mode (%ld reports)\n", nMouse);
    if (!noRetry && now() - lastModeSet > 1) setMode(3);                     // pad fell back to mouse mode (sleep, reset)
}
static void added(void *c, IOReturn r, void *s, IOHIDDeviceRef d) {
    bool touch = prop(d, CFSTR(kIOHIDPrimaryUsagePageKey)) == 0xd;
    if (mouseMode && touch) return;
    IOReturn o = IOHIDDeviceOpen(d, touch || mouseMode ? kIOHIDOptionsTypeSeizeDevice : 0); // seized: macOS no longer moves the pointer itself
    if (o && touch) o = IOHIDDeviceOpen(d, 0);
    printf("%s interface open: 0x%x\n", touch ? "touch" : "mouse", o);
    if (o) return;
    IOHIDDeviceRegisterInputReportCallback(d, bufs[touch], sizeof bufs[touch], touch ? onTouch : onMouse, NULL);
    if (mouseMode) pad = d;
    if (touch) { pad = d; nMouse = 0; handshake(); showStatus(); }
}
static void removed(void *c, IOReturn r, void *s, IOHIDDeviceRef d) {
    if (d != pad) return;
    pad = NULL; letGo(); showStatus(); puts("touchpad unplugged");
}
static void quit(void) {
    letGo();
    if (!mouseMode) setMode(0);
    setStatus(NULL);
    printf("mouse reports=%ld ", mRep);
    printf("frames=%ld maxFingers=%ld move=%ld scroll=%ld inertia=%ld left=%ld right=%ld\n", nFrames, maxFingersSeen, nMove, nScroll, nMomentum, nClick[0], nClick[1]);
    exit(0);
}

// ---- self test: synthetic raw reports, nothing is posted ----
static double T = 100;
static void feed(int n, const double xy[][2], bool btn) {
    uint8_t r[REPORT_LEN] = { 4 }; Frame f;
    for (int i = 0; i < n; i++) { uint16_t x = xy[i][0] / MM_PER_COUNT, y = xy[i][1] / MM_PER_COUNT; uint8_t *c = r + 1 + i * 5; c[0] = 3 | i << 2; c[1] = x; c[2] = x >> 8; c[3] = y; c[4] = y >> 8; }
    r[28] = n; r[29] = btn; T += 0.008; parse(r, sizeof r, T, &f); handle(&f);
}
static void reset(void) { memset(nAct, 0, sizeof nAct); pendingRight = -1; mLatched = false; mState = 0; nMove = nScroll = nMomentum = nClick[0] = nClick[1] = nSwipe = nZoom = 0; sumZoom = lastSwipeOfs = 0; sumScrollX = sumScrollY = 0; T += 1; }
static int selftest(void) {
    dryRun = true; int bad = 0;
#define CHECK(name, cond) do { bool ok = (cond); printf("%s %s\n", ok ? "ok  " : "FAIL", name); bad += !ok; } while (0)
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 40 + i, 50 }}, 0); feed(0, NULL, 0);
    CHECK("one finger moves, no scroll or click", nMove > 20 && !nScroll && !nClick[0]);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 60, 30 + i }, { 80, 30 + i }}, 0); feed(0, NULL, 0);
    CHECK("two fingers down scroll (natural), no move or click", sumScrollY > 200 && !sumScrollX && !nMove && !nClick[1]);
    CHECK("flick starts inertia", mState == 1); 
    { double t = mT; int k = 0; while (mState && k++ < 2000) momentumTick(t += 0.008); CHECK("inertia ends", !mState && k < 600); }
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 60, 30 + i }, { 80, 30 + i }}, 0); for (int i = 0; i < 10; i++) feed(2, (double[][2]){{ 60, 59 }, { 80, 59 }}, 0); feed(0, NULL, 0);
    CHECK("stopping before lifting gives no inertia", mState == 0);
    reset(); for (int i = 0; i < 8; i++) feed(1, (double[][2]){{ 60, 50 }}, 0); feed(0, NULL, 0);
    CHECK("tap = left click", nClick[0] == 1 && !nClick[1]);
    reset(); for (int i = 0; i < 8; i++) feed(2, (double[][2]){{ 60, 50 }, { 80, 50 }}, 0); feed(0, NULL, 0); bool waits = !nClick[1]; tapTick(T + 0.1); waits &= !nClick[1]; tapTick(T + 0.3);
    CHECK("two-finger tap = right click", waits && nClick[1] == 1 && !nClick[0]);
    reset(); feed(1, (double[][2]){{ 30, 105 }}, 0); feed(1, (double[][2]){{ 30, 105 }}, 1); feed(1, (double[][2]){{ 30, 105 }}, 0); feed(0, NULL, 0);
    CHECK("press lower left = one left click", nClick[0] == 1 && !nClick[1] && heldButton == -1);
    reset(); feed(1, (double[][2]){{ 130, 105 }}, 0); feed(1, (double[][2]){{ 130, 105 }}, 1); feed(1, (double[][2]){{ 130, 105 }}, 0); feed(0, NULL, 0);
    CHECK("press lower right = one left click", nClick[0] == 1 && !nClick[1] && heldButton == -1);
    reset(); for (int i = 0; i < 10; i++) feed(2, (double[][2]){{ 60, 50 }, { 80, 52 }}, i > 6); feed(0, NULL, 0);
    CHECK("two-finger press = one right click", nClick[1] == 1 && !nClick[0] && heldButton == -1);
    reset(); for (int i = 0; i < 10; i++) feed(2, (double[][2]){{ 60, 50 }, { 153, 90 }}, i > 6); feed(0, NULL, 0);
    CHECK("press with the palm on the rim = left click", nClick[0] == 1 && !nClick[1]);
    reset(); for (int i = 0; i < 10; i++) feed(2, (double[][2]){{ 90, 45 }, { 60, 95 }}, i > 6); feed(0, NULL, 0);
    CHECK("press with the thumb resting = left click", nClick[0] == 1 && !nClick[1]);
    reset(); for (int i = 0; i < 8; i++) feed(i == 4 ? 2 : 1, (double[][2]){{ 60, 50 }, { 80, 50 }}, i > 3); feed(0, NULL, 0);
    CHECK("press while a finger brushes the pad = left click", nClick[0] == 1 && !nClick[1]);
    reset(); for (int i = 0; i < 8; i++) feed(i == 4 ? 2 : 1, (double[][2]){{ 60, 50 }, { 80, 50 }}, 0); feed(0, NULL, 0); tapTick(T + 1);
    CHECK("tap while a finger brushes the pad = left click", nClick[0] == 1 && !nClick[1]);
    reset(); feed(1, (double[][2]){{ 30, 105 }}, 1); for (int i = 0; i < 20; i++) feed(2, (double[][2]){{ 30, 105 }, { 60 + i, 50 }}, 1); bool held = heldButton == 0; feed(0, NULL, 0);
    CHECK("thumb press + finger = drag, not scroll", held && nMove > 10 && !nScroll && heldButton == -1);
    reset(); for (int i = 0; i < 30; i++) feed(3, (double[][2]){{ 90 - i, 50 }, { 110 - i, 48 }, { 130 - i, 50 }}, 0); feed(2, (double[][2]){{ 60, 50 }, { 80, 48 }}, 0); feed(2, (double[][2]){{ 55, 50 }, { 75, 48 }}, 0); feed(1, (double[][2]){{ 50, 50 }}, 0); feed(1, (double[][2]){{ 45, 50 }}, 0); feed(0, NULL, 0);
    CHECK("three fingers left = desktop swipe only", lastSwipeAxis == 1 && lastSwipeOfs > 0.3 && !nScroll && !nMove && !nClick[0] && !nClick[1] && !g.axis);
    reset(); for (int i = 0; i < 30; i++) feed(3, (double[][2]){{ 60, 90 - i }, { 80, 88 - i }, { 100, 90 - i }}, 0); feed(0, NULL, 0);
    CHECK("three fingers up = Mission Control swipe only", lastSwipeAxis == 2 && lastSwipeOfs > 0.3 && !nScroll && !nMove);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 70 - i * .5, 50 }, { 80 + i * .5, 50 }}, 0); feed(0, NULL, 0);
    CHECK("spreading two fingers zooms in, no scroll", sumZoom > 0.3 && !nScroll && !nClick[1]);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 50 + i, 50 }, { 80, 50 }}, 0); feed(0, NULL, 0);
    CHECK("pinching with one moving finger zooms out", sumZoom < -0.3 && !nScroll);
#define F4(dx, dy, k) (double[][2]){{ 40 + (dx) - (k), 60 + (dy) }, { 60 + (dx), 45 + (dy) - (k) }, { 80 + (dx), 45 + (dy) - (k) }, { 100 + (dx) + (k), 60 + (dy) }}
#define ONLY(a, k) ({ long o = 0; for (int q = 1; q < A_COUNT; q++) if (q != (a)) o += nAct[q]; o == 0 && nAct[a] == (k); })
#define QUIET (!nMove && !nScroll && !nZoom && !nClick[0] && !nClick[1])
    reset(); for (int i = 0; i < 8; i++) feed(3, (double[][2]){{ 60, 50 }, { 80, 50 }, { 100, 50 }}, 0); feed(1, (double[][2]){{ 60, 50 }}, 0); feed(0, NULL, 0);
    CHECK("three-finger tap = middle click only", ONLY(A_NEWTAB, 1) && QUIET && !nSwipe);
    reset(); feed(2, F4(0, 0, 0), 0); for (int i = 0; i < 8; i++) feed(4, F4(0, 0, 0), 0); feed(2, F4(0, 0, 0), 0); feed(0, NULL, 0); tapTick(T + 1);
    CHECK("four-finger tap = screenshot only", ONLY(A_SHOT, 1) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 60; i++) feed(3, (double[][2]){{ 60, 50 }, { 80, 50 }, { 100, 50 }}, 0); feed(0, NULL, 0);
    CHECK("three fingers resting do nothing", ONLY(A_NONE, 0) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 40; i++) feed(4, F4(i, 0, 0), 0); feed(0, NULL, 0);
    CHECK("four fingers right = next tab, no desktop swipe", ONLY(A_NEXTTAB, 2) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 18; i++) feed(4, F4(-i, 0, 0), 0); feed(0, NULL, 0);
    CHECK("short four fingers left = one previous tab", ONLY(A_PREVTAB, 1) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 40; i++) feed(4, F4(0, i, 0), 0); feed(0, NULL, 0);
    CHECK("four fingers down = minimize once", ONLY(A_MINIMIZE, 1) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 40; i++) feed(4, F4(0, -i, 0), 0); feed(0, NULL, 0);
    CHECK("four fingers up = Mission Control", ONLY(A_NONE, 0) && QUIET && lastSwipeAxis == 2 && lastSwipeOfs > 0.3);
    reset(); for (int i = 0; i < 30; i++) feed(4, F4(0, 0, 30 - i), 0); feed(0, NULL, 0);
    CHECK("four fingers pinch in = apps", ONLY(A_NONE, 0) && QUIET && lastSwipeAxis == 3 && lastSwipeOfs > 0.4 && !g.axis);
    reset(); for (int i = 0; i < 30; i++) feed(4, F4(0, 0, i), 0); feed(0, NULL, 0);
    CHECK("four fingers spread = desktop", ONLY(A_NONE, 0) && QUIET && lastSwipeAxis == 3 && lastSwipeOfs < -0.4);
    reset(); for (int k = 0; k < 2; k++) { for (int i = 0; i < 6; i++) feed(2, (double[][2]){{ 60, 50 }, { 80, 50 }}, 0); feed(0, NULL, 0); T += 0.08; tapTick(T); } tapTick(T + 1);
    CHECK("two-finger double tap = smart zoom, no right click", ONLY(A_SMARTZOOM, 1) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 152, 80 - i }}, 0); feed(0, NULL, 0);
    CHECK("right edge up = volume up only", nAct[A_VOLUP] >= 5 && ONLY(A_VOLUP, nAct[A_VOLUP]) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 152, 30 + i }}, 0); feed(0, NULL, 0);
    CHECK("right edge down = volume down only", nAct[A_VOLDOWN] >= 5 && ONLY(A_VOLDOWN, nAct[A_VOLDOWN]) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 152 - i, 60 }}, 0); feed(0, NULL, 0);
    CHECK("leaving the edge sideways moves the pointer", ONLY(A_NONE, 0) && nMove > 10);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 120, 30 + i }}, 0); feed(0, NULL, 0);
    CHECK("vertical move off the edge keeps the volume", ONLY(A_NONE, 0) && nMove > 10);
    reset(); for (int i = 0; i < 8; i++) feed(1, (double[][2]){{ 6, 6 }}, 0); feed(0, NULL, 0);
    CHECK("top left corner tap = app, no click", ONLY(A_APP, 1) && QUIET);
    reset(); for (int i = 0; i < 8; i++) feed(1, (double[][2]){{ 150, 6 }}, 0); feed(0, NULL, 0);
    CHECK("top right corner tap = mute, no click", ONLY(A_MUTE, 1) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 4, 80 - i }}, 0); feed(0, NULL, 0);
    CHECK("left edge up = brighter only", nAct[A_LIGHTUP] >= 5 && ONLY(A_LIGHTUP, nAct[A_LIGHTUP]) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 4, 30 + i }}, 0); feed(0, NULL, 0);
    CHECK("left edge down = darker only", nAct[A_LIGHTDOWN] >= 5 && ONLY(A_LIGHTDOWN, nAct[A_LIGHTDOWN]) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 4 + i, 60 }}, 0); feed(0, NULL, 0);
    CHECK("leaving the left edge sideways moves the pointer", ONLY(A_NONE, 0) && nMove > 10);
    reset(); for (int i = 0; i < 40; i++) feed(i < 12 ? 3 : 4, F4(i, 0, 0), 0); feed(0, NULL, 0);
    CHECK("fourth finger landing late still changes tab", nAct[A_NEXTTAB] >= 1 && ONLY(A_NEXTTAB, nAct[A_NEXTTAB]) && QUIET && !g.axis && lastSwipeOfs == 0);
    reset(); for (int i = 0; i < 40; i++) feed(i % 3 ? 4 : 3, F4(-i, 0, 0), 0); feed(0, NULL, 0);
    CHECK("fourth finger flickering still changes tab", nAct[A_PREVTAB] >= 1 && ONLY(A_PREVTAB, nAct[A_PREVTAB]) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 40; i++) feed(i < 12 ? 3 : 4, F4(0, i, 0), 0); feed(0, NULL, 0);
    CHECK("fourth finger landing late still minimizes", ONLY(A_MINIMIZE, 1) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(3, (double[][2]){{ 60, 50 + i }, { 80, 48 + i }, { 100, 50 + i }}, 0); feed(0, NULL, 0);
    CHECK("three fingers down = windows of the app", ONLY(A_NONE, 0) && QUIET && lastSwipeAxis == 2 && lastSwipeOfs < -0.3);
    memset(on, 0, sizeof on);
    reset(); for (int i = 0; i < 40; i++) feed(4, F4(i, 0, 0), 0); feed(0, NULL, 0); for (int i = 0; i < 40; i++) feed(4, F4(0, i, 0), 0); feed(0, NULL, 0); for (int i = 0; i < 30; i++) feed(4, F4(0, 0, i), 0); feed(0, NULL, 0);
    for (int i = 0; i < 30; i++) feed(3, F4(i, 0, 0), 0); feed(0, NULL, 0); for (int i = 0; i < 30; i++) feed(3, F4(0, -i, 0), 0); feed(0, NULL, 0); for (int n = 3; n < 5; n++) { for (int i = 0; i < 8; i++) feed(n, F4(0, 0, 0), 0); feed(0, NULL, 0); }
    for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 70 - i * .5, 50 }, { 80 + i * .5, 50 }}, 0); feed(0, NULL, 0);
    CHECK("gestures switched off do nothing", ONLY(A_NONE, 0) && QUIET && !nSwipe);
    reset(); for (int i = 0; i < 6; i++) feed(2, (double[][2]){{ 60, 50 }, { 80, 50 }}, 0); feed(0, NULL, 0);
    CHECK("without smart zoom the right click is immediate", nClick[1] == 1);
    memset(on, 1, sizeof on); int upL = edgeUp[0], cR = cornerAct[1]; edgeUp[0] = cornerAct[1] = A_NONE;
    reset(); for (int i = 0; i < 30; i++) feed(1, (double[][2]){{ 4, 80 - i }}, 0); feed(0, NULL, 0);
    CHECK("edge switched off moves the pointer", ONLY(A_NONE, 0) && nMove > 10);
    reset(); for (int i = 0; i < 8; i++) feed(1, (double[][2]){{ 150, 6 }}, 0); feed(0, NULL, 0);
    CHECK("corner switched off = left click", ONLY(A_NONE, 0) && nClick[0] == 1);
    edgeUp[0] = upL; cornerAct[1] = cR;
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 130 - i, 50 }, { 150 - i, 50 }}, 0); feed(1, (double[][2]){{ 100, 50 }}, 0); feed(1, (double[][2]){{ 95, 50 }}, 0); feed(0, NULL, 0);
    CHECK("two fingers in from the right edge = notifications only", ONLY(A_NOTIF, 1) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 130, 80 - i }, { 150, 80 - i }}, 0); feed(0, NULL, 0);
    CHECK("scrolling along the right edge still scrolls", ONLY(A_NONE, 0) && sumScrollY < -200);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 110 - i, 50 }, { 130 - i, 50 }}, 0); feed(0, NULL, 0);
    CHECK("two fingers left away from the edge still scroll", ONLY(A_NONE, 0) && sumScrollX < -200);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 5 + i, 50 }, { 25 + i, 50 }}, 0); feed(1, (double[][2]){{ 35, 50 }}, 0); feed(0, NULL, 0);
    CHECK("two fingers in from the left edge = Spotlight only", ONLY(A_SPOTLIGHT, 1) && QUIET);
    reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 5, 80 - i }, { 25, 80 - i }}, 0); feed(0, NULL, 0);
    CHECK("scrolling along the left edge still scrolls", ONLY(A_NONE, 0) && sumScrollY < -200);
    slideLeft = A_NONE; reset(); for (int i = 0; i < 30; i++) feed(2, (double[][2]){{ 5 + i, 50 }, { 25 + i, 50 }}, 0); feed(0, NULL, 0); slideLeft = A_SPOTLIGHT;
    CHECK("left edge slide switched off scrolls", ONLY(A_NONE, 0) && sumScrollX > 200);
    threeDrag = true;
    reset(); for (int i = 0; i < 30; i++) feed(i == 15 ? 2 : 3, F4(i, i, 0), 0); held = heldButton == 0; feed(2, F4(30, 30, 0), 0); feed(1, F4(30, 30, 0), 0); feed(0, NULL, 0);
    CHECK("three-finger drag = one press held, pointer moves", held && nClick[0] == 1 && heldButton == -1 && nMove > 10 && !nSwipe && !nScroll && !nClick[1] && ONLY(A_NONE, 0));
    reset(); for (int i = 0; i < 40; i++) feed(i < 12 ? 3 : 4, F4(i, 0, 0), 0); feed(0, NULL, 0);
    CHECK("three-finger drag: a late fourth finger changes tab", nAct[A_NEXTTAB] >= 1 && heldButton == -1);
    reset(); for (int i = 0; i < 8; i++) feed(3, F4(0, 0, 0), 0); feed(0, NULL, 0);
    CHECK("three-finger drag: tap is still a middle click", ONLY(A_NEWTAB, 1) && QUIET);
    threeDrag = false;
#define M(b, x, y, o) mouseReport((uint8_t[]){ b, (uint8_t)(x), (uint8_t)(y), 0 }, 4, T += 0.008, o)
    reset(); for (int i = 0; i < 20; i++) M(0, 5, 0, false);
    CHECK("mouse mode: slide moves pointer", nMove > 10 && !nScroll);
    reset(); M(2, 0, 0, false); for (int i = 0; i < 20; i++) M(2, 0, 10, false); M(0, 0, 0, false);
    CHECK("mouse mode: right hold + slide scrolls, no right click", sumScrollY > 200 && !nMove && !nClick[1]);
    { double before = sumScrollY; for (int i = 0; i < 20; i++) { M(0, 0, 10, false); mouseTick(T); } CHECK("mouse mode: scroll continues after release", sumScrollY > before + 200 && !nMove); }
    mouseTick(T + 0.05); CHECK("mouse mode: lifting the finger gives inertia", mState == 1 && !g.scrolling);
    T += 0.3; for (int i = 0; i < 5; i++) M(0, 0, 10, false); CHECK("mouse mode: second stroke still scrolls", !nMove && mState == 0);
    mouseTick(T + 0.05); mouseTick(T += 0.7); for (int i = 0; i < 5; i++) M(0, 5, 0, false); CHECK("mouse mode: pointer is back after a pause", nMove > 2);
    reset(); M(2, 0, 0, false); M(2, 1, 0, false); M(0, 0, 0, false);
    CHECK("mouse mode: short right press = right click", nClick[1] == 1 && !nScroll);
    reset(); for (int i = 0; i < 20; i++) M(0, 0, -10, true); M(0, 3, 0, false);
    CHECK("mouse mode: Option + slide scrolls", sumScrollY < -200);
    reset(); M(1, 0, 0, false); for (int i = 0; i < 20; i++) M(1, 5, 5, false); M(0, 0, 0, false);
    CHECK("mouse mode: left hold + slide drags", nClick[0] == 1 && nMove > 10 && !nScroll && heldButton == -1);
    return bad != 0;
}

int main(int argc, char **argv) {
    double seconds = 0; bool service = false, asked = false; setvbuf(stdout, NULL, _IOLBF, 0);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest")) return selftest();
        else if (!strcmp(argv[i], "--swipe") && i + 2 < argc) {   // post one synthetic swipe: axis, signed distance
            int ax = atoi(argv[i + 1]); double to = atof(argv[i + 2]); swipeEvent(ax, to / 50, 0, 1);
            for (int k = 1; k <= 25; k++) { usleep(10000); swipeEvent(ax, to * k / 25, 0, 2); } swipeEvent(ax, to, to * 4, 4); usleep(200000); return 0; }
        else if (!strcmp(argv[i], "--do") && i + 1 < argc) {      // run one shortcut
            src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
            for (int a = 1; a < A_COUNT; a++) if (!strcmp(argv[i + 1], actionNames[a])) act(a);
            usleep(300000); return 0; }
        else if (!strcmp(argv[i], "--slide") && i + 1 < argc) {   // post one synthetic horizontal two-finger slide, pixels per step
            src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState); double d = atof(argv[i + 1]);
            for (int k = 0; k < 26; k++) { scroll(d, 0, k ? 2 : 1, 0); usleep(12000); } scroll(0, 0, 4, 0); usleep(200000); return 0; }
        else if (!strcmp(argv[i], "--service")) service = true;
        else if (!strcmp(argv[i], "--asked")) asked = true;
        else if (!strcmp(argv[i], "--verbose")) verbose = true;
        else if (!strcmp(argv[i], "--mouse")) mouseMode = true;
        else if (!strcmp(argv[i], "--no-retry")) noRetry = true;
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else { fprintf(stderr, "usage: trackpad [--seconds N] [--verbose] [--selftest]\n"); return 2; }
    }
    // Without both permissions, leave the pad in mouse mode so the pointer keeps working.
    bool post = CGPreflightPostEventAccess(), listen = IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) == kIOHIDAccessTypeGranted;
    printf("permissions: accessibility=%d input-monitoring=%d\n", post, listen);
    if ((!post || !listen) && !asked) { if (!post) CGRequestPostEventAccess(); if (!listen) IOHIDRequestAccess(kIOHIDRequestTypeListenEvent); }
    if (!post || !listen) {
        if (!service) return 3;
        setStatus(CFSTR("permission"));
        char self[4096]; uint32_t n = sizeof self; _NSGetExecutablePath(self, &n);   // ask once, then look again every 3 s in a fresh process
        char *av[argc + 2]; memcpy(av, argv, argc * sizeof *av); int k = argc; if (!asked) av[k++] = "--asked"; av[k] = NULL;   // same options as before
        sleep(3); execv(self, av); return 3;
    }

    Boolean has = false; Boolean nat = CFPreferencesGetAppBooleanValue(CFSTR("com.apple.swipescrolldirection"), kCFPreferencesAnyApplication, &has);
    naturalScroll = has ? nat : true;
    src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState); CGEventSourceSetLocalEventsSuppressionInterval(src, 0);

    CFPreferencesSetAppValue(CFSTR("paused"), NULL, PREFS);       // a restart always brings the gestures back
    loadSettings(); showStatus();
    CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), NULL, settingsChanged, CFSTR("local.amazon-touchpad.changed"), NULL, CFNotificationSuspensionBehaviorDeliverImmediately);

    mgr = IOHIDManagerCreate(NULL, 0); int vid = VID, pid = PID;
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(q, CFSTR(kIOHIDVendorIDKey), CFNumberCreate(NULL, kCFNumberIntType, &vid));
    CFDictionarySetValue(q, CFSTR(kIOHIDProductIDKey), CFNumberCreate(NULL, kCFNumberIntType, &pid));
    IOHIDManagerSetDeviceMatching(mgr, q);
    IOHIDManagerRegisterDeviceMatchingCallback(mgr, added, NULL);
    IOHIDManagerRegisterDeviceRemovalCallback(mgr, removed, NULL);
    IOHIDManagerScheduleWithRunLoop(mgr, CFRunLoopGetMain(), kCFRunLoopCommonModes);

    int sigs[] = { SIGINT, SIGTERM, SIGHUP };
    for (int i = 0; i < 3; i++) {
        signal(sigs[i], SIG_IGN);
        dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, sigs[i], 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler(s, ^{ quit(); }); dispatch_resume(s);
    }
    if (seconds > 0) dispatch_after(dispatch_time(0, seconds * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ quit(); });
    dispatch_source_t tick = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(tick, DISPATCH_TIME_NOW, NSEC_PER_SEC / 120, NSEC_PER_MSEC);
    dispatch_source_set_event_handler(tick, ^{ momentumTick(now()); tapTick(now()); if (mouseMode) mouseTick(now()); }); dispatch_resume(tick);
    CFRunLoopRun();
}
