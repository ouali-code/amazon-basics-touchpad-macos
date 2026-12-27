#include "touchpad.h"
#include <CoreFoundation/CoreFoundation.h>

static CFMessagePortRef port;

static void closePort(void) {
    if (port) CFRelease(port);
    port = NULL;
}

bool sendDrawing(int message, const double *values, int count) {
    if (message == DRAWING_START) {
        closePort();
        port = CFMessagePortCreateRemote(NULL, CFSTR("local.padgriffe"));
    }
    if (!port) return false;

    CFDataRef data = CFDataCreate(NULL, (const UInt8 *)values, count * sizeof *values);
    double patience = message == DRAWING_POINT ? 0 : 0.1;
    bool sent = CFMessagePortSendRequest(port, message, data, patience, 0, NULL, NULL) ==
        kCFMessagePortSuccess;
    CFRelease(data);

    bool over = message == DRAWING_END || message == DRAWING_CANCEL;
    if (over || (message == DRAWING_START && !sent)) closePort();
    return sent;
}

static CFDataRef actionRequested(
    CFMessagePortRef local, SInt32 number, CFDataRef data, void *context) {
    UInt8 done = runRequestedAction(number, now(), frontApp());
    writeLog("PadGriffe asks for action %d: %s", (int)number, done ? "done" : "refused");
    return CFDataCreate(NULL, &done, 1);
}

void listenToPadGriffe(void) {
    CFMessagePortRef local =
        CFMessagePortCreateLocal(NULL, CFSTR("local.padglisse"), actionRequested, NULL, NULL);
    if (!local) {
        writeLog("port local.padglisse is taken: no actions from PadGriffe");
        return;
    }
    CFRunLoopAddSource(CFRunLoopGetMain(), CFMessagePortCreateRunLoopSource(NULL, local, 0),
        kCFRunLoopCommonModes);
}
