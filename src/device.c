#include "touchpad.h"
#include <IOKit/hid/IOHIDManager.h>

enum { VENDOR = 0x248a, PRODUCT = 0x8278, DIGITIZER_PAGE = 0x0d };
enum { MODE_REPORT = 3, SELECTION_REPORT = 5, CAPABILITIES_REPORT = 9, CERTIFICATE_REPORT = 1 };
enum { MOUSE_MODE = 0, TOUCHPAD_MODE = 3 };

static IOHIDDeviceRef touchpad;
static bool paused;
static double lastModeChange = -10;
static long mouseReports;
static void (*whenFrameReceived)(void);

static void showStatus(void) {
    if (!touchpad)
        setStatus("unplugged");
    else
        setStatus(paused ? "paused" : "running");
}

static void setMode(uint8_t mode) {
    if (!touchpad) return;
    uint8_t modeReport[] = {MODE_REPORT, mode};
    uint8_t selectionReport[] = {SELECTION_REPORT, 3};
    IOReturn modeError = IOHIDDeviceSetReport(
        touchpad, kIOHIDReportTypeFeature, MODE_REPORT, modeReport, sizeof modeReport);
    IOReturn selectionError = 0;
    if (mode == TOUCHPAD_MODE) {
        selectionError = IOHIDDeviceSetReport(touchpad, kIOHIDReportTypeFeature, SELECTION_REPORT,
            selectionReport, sizeof selectionReport);
    }
    lastModeChange = now();
    writeLog("mode %s: 0x%x 0x%x", mode == TOUCHPAD_MODE ? "touchpad" : "mouse", modeError,
        selectionError);
}

static void introduceOurselves(void) {
    uint8_t answer[257];
    CFIndex length = 2;
    IOReturn capabilities = IOHIDDeviceGetReport(
        touchpad, kIOHIDReportTypeFeature, CAPABILITIES_REPORT, answer, &length);
    length = sizeof answer;
    IOReturn certificate = IOHIDDeviceGetReport(
        touchpad, kIOHIDReportTypeFeature, CERTIFICATE_REPORT, answer, &length);
    writeLog("handshake: capabilities 0x%x certificate 0x%x", capabilities, certificate);
    setMode(paused ? MOUSE_MODE : TOUCHPAD_MODE);
}

static void touchReport(void *context, IOReturn result, void *sender, IOHIDReportType type,
    uint32_t id, uint8_t *report, CFIndex length) {
    Frame frame;
    if (!readReport(report, length, now(), &frame)) return;
    handleFrame(&frame);
    whenFrameReceived();
}

static void mouseReport(void *context, IOReturn result, void *sender, IOHIDReportType type,
    uint32_t id, uint8_t *report, CFIndex length) {
    if (paused) return;
    if (++mouseReports == 1 || mouseReports % 200 == 0)
        writeLog("still in mouse mode (%ld reports)", mouseReports);
    if (now() - lastModeChange > 1) setMode(TOUCHPAD_MODE);
}

static int numberProperty(IOHIDDeviceRef device, CFStringRef key) {
    int value = 0;
    CFTypeRef number = IOHIDDeviceGetProperty(device, key);
    if (number) CFNumberGetValue(number, kCFNumberIntType, &value);
    return value;
}

static void plugged(void *context, IOReturn result, void *sender, IOHIDDeviceRef device) {
    static uint8_t buffers[2][257];
    bool touch = numberProperty(device, CFSTR(kIOHIDPrimaryUsagePageKey)) == DIGITIZER_PAGE;
    IOReturn error =
        IOHIDDeviceOpen(device, touch ? kIOHIDOptionsTypeSeizeDevice : kIOHIDOptionsTypeNone);
    if (error && touch) error = IOHIDDeviceOpen(device, kIOHIDOptionsTypeNone);
    writeLog("%s interface open: 0x%x", touch ? "touch" : "mouse", error);
    if (error) return;

    IOHIDDeviceRegisterInputReportCallback(
        device, buffers[touch], sizeof buffers[touch], touch ? touchReport : mouseReport, NULL);
    if (!touch) return;
    touchpad = device;
    mouseReports = 0;
    introduceOurselves();
    showStatus();
}

static void unplugged(void *context, IOReturn result, void *sender, IOHIDDeviceRef device) {
    if (device != touchpad) return;
    touchpad = NULL;
    releaseEverything();
    showStatus();
    writeLog("touchpad unplugged");
}

void applyPause(void) {
    bool wanted = pauseRequested();
    if (wanted == paused) return;
    paused = wanted;
    releaseEverything();
    setMode(paused ? MOUSE_MODE : TOUCHPAD_MODE);
    showStatus();
}

void startDevice(void (*frameReceived)(void)) {
    whenFrameReceived = frameReceived;
    showStatus();

    int vendor = VENDOR, product = PRODUCT;
    CFMutableDictionaryRef wanted = CFDictionaryCreateMutable(
        NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(
        wanted, CFSTR(kIOHIDVendorIDKey), CFNumberCreate(NULL, kCFNumberIntType, &vendor));
    CFDictionarySetValue(
        wanted, CFSTR(kIOHIDProductIDKey), CFNumberCreate(NULL, kCFNumberIntType, &product));

    IOHIDManagerRef manager = IOHIDManagerCreate(NULL, kIOHIDOptionsTypeNone);
    IOHIDManagerSetDeviceMatching(manager, wanted);
    IOHIDManagerRegisterDeviceMatchingCallback(manager, plugged, NULL);
    IOHIDManagerRegisterDeviceRemovalCallback(manager, unplugged, NULL);
    IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
}

void stopDevice(void) {
    releaseEverything();
    setMode(MOUSE_MODE);
    setStatus(NULL);
}
