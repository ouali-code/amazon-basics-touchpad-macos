#include <stdio.h>
#include "../src/keyboard.h"
#include "hand.h"

static int keyForZ(CFStringRef layoutName) {
    const void *key = kTISPropertyInputSourceID, *value = layoutName;
    CFDictionaryRef wanted = CFDictionaryCreate(
        NULL, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef layouts = TISCreateInputSourceList(wanted, true);
    return layouts && CFArrayGetCount(layouts)
        ? keyCodeFor('z', (TISInputSourceRef)CFArrayGetValueAtIndex(layouts, 0))
        : -1;
}

static void testBrokenReport(void) {
    restart();
    for (int i = 0; i < 10; i++) touchWithSameNumber();
    lift();
    check("five fingers with the same number = one tap",
        only(ACTION_SCREENSHOT, 1) && quiet() && !gesturesBusy());
}

int main(void) {
    useDefaultSettings();
    testTouches();
    testEdges();
    testDrawings();
    testBrokenReport();
    check("Z is found on QWERTY and on AZERTY",
        keyForZ(CFSTR("com.apple.keylayout.US")) == kVK_ANSI_Z &&
            keyForZ(CFSTR("com.apple.keylayout.French-PC")) == kVK_ANSI_W);
    printf("%s\n", failures ? "Some tests failed." : "All tests passed.");
    return failures != 0;
}
