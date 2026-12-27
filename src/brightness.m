#import <AppKit/AppKit.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#include <IOKit/i2c/IOI2CInterface.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include "output.h"
#include "touchpad.h"

#define SCREEN_ADDRESS 0x6e
#define LUMINANCE 0x10
#define STEPS 20.0

extern void CGSServiceForDisplayNumber(CGDirectDisplayID display, io_service_t *service);

@protocol BrightnessOverlay
+ (id)sharedManager;
- (void)showImage:(long long)image
       onDisplayID:(unsigned)display
          priority:(unsigned)priority
     msecUntilFade:(unsigned)delay
    filledChiclets:(unsigned)filled
     totalChiclets:(unsigned)total
            locked:(BOOL)locked;
@end

static void sendBytes(IOI2CConnectRef screen, uint8_t *bytes, int count) {
    bytes[count - 1] = SCREEN_ADDRESS;
    for (int i = 0; i < count - 1; i++) bytes[count - 1] ^= bytes[i];
    IOI2CRequest request = {
        .sendAddress = SCREEN_ADDRESS,
        .sendTransactionType = kIOI2CSimpleTransactionType,
        .sendBuffer = (vm_address_t)bytes,
        .sendBytes = count,
    };
    IOI2CSendRequest(screen, 0, &request);
}

static bool readLevel(IOI2CConnectRef screen, int *level, int *maximum) {
    for (int attempt = 0; attempt < 5; attempt++) {
        uint8_t question[5] = {0x51, 0x82, 0x01, LUMINANCE};
        sendBytes(screen, question, sizeof question);
        usleep(40000 + attempt * 20000);

        uint8_t answer[12] = {0};
        IOI2CRequest request = {
            .replyAddress = SCREEN_ADDRESS | 1,
            .replyTransactionType = kIOI2CSimpleTransactionType,
            .replyBuffer = (vm_address_t)answer,
            .replyBytes = 11,
        };
        IOI2CSendRequest(screen, 0, &request);

        uint8_t checksum = 0x50;
        for (int i = 0; i < 10; i++) checksum ^= answer[i];
        if (answer[2] != 2 || answer[4] != LUMINANCE || checksum != answer[10]) continue;
        *maximum = answer[6] << 8 | answer[7];
        *level = answer[8] << 8 | answer[9];
        return *maximum > 0;
    }
    return false;
}

static void writeLevel(IOI2CConnectRef screen, int level) {
    uint8_t order[7] = {0x51, 0x84, 0x03, LUMINANCE, level >> 8, level & 255};
    sendBytes(screen, order, sizeof order);
}

static void showOverlay(CGDirectDisplayID display, int level, int maximum) {
    static Class overlay;
    if (!overlay) {
        dlopen("/System/Library/PrivateFrameworks/OSD.framework/OSD", RTLD_LAZY);
        overlay = NSClassFromString(@"OSDManager");
    }
    SEL show = @selector(showImage:
                       onDisplayID:priority:msecUntilFade:filledChiclets:totalChiclets:locked:);
    if (![overlay instancesRespondToSelector:show]) return;
    [[(id)overlay sharedManager] showImage:1
                               onDisplayID:display
                                  priority:0x1f4
                             msecUntilFade:1000
                            filledChiclets:level * 16 / maximum
                             totalChiclets:16
                                    locked:NO];
}

static void adjust(IOI2CConnectRef screen, CGDirectDisplayID display, int steps) {
    static CGDirectDisplayID knownDisplay;
    static double knownAt = -10;
    static int level, maximum;
    bool known = display == knownDisplay && now() - knownAt < 2;
    if (!known && !readLevel(screen, &level, &maximum)) {
        writeLog("brightness: the screen does not answer");
        return;
    }
    level = fmin(fmax(level + steps * maximum / STEPS, 0), maximum);
    knownDisplay = display;
    knownAt = now();
    writeLevel(screen, level);
    showOverlay(display, level, maximum);
    usleep(50000);
}

static void adjustDisplay(CGDirectDisplayID display, int steps) {
    io_service_t framebuffer = 0, bus = 0;
    IOI2CConnectRef screen = NULL;
    CGSServiceForDisplayNumber(display, &framebuffer);
    bool opened = framebuffer && !IOFBCopyI2CInterfaceForBus(framebuffer, 0, &bus) &&
        !IOI2CInterfaceOpen(bus, 0, &screen);
    if (opened) {
        adjust(screen, display, steps);
        IOI2CInterfaceClose(screen, 0);
    } else {
        writeLog("brightness: no access to this screen");
    }
    if (bus) IOObjectRelease(bus);
}

static CGDirectDisplayID displayUnderPointer(void) {
    CGDirectDisplayID display = 0;
    uint32_t found = 0;
    CGGetDisplaysWithPoint(pointerPosition(), 1, &display, &found);
    return found ? display : CGMainDisplayID();
}

void changeBrightness(int direction) {
    static dispatch_queue_t queue;
    static _Atomic int waiting;
    if (!queue) queue = dispatch_queue_create("brightness", NULL);

    CGDirectDisplayID display = displayUnderPointer();
    waiting += direction;
    dispatch_async(queue, ^{
      @autoreleasepool {
          int steps = atomic_exchange(&waiting, 0);
          if (steps) adjustDisplay(display, steps);
      }
    });
}
