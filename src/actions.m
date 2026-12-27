#import <AppKit/AppKit.h>
#include <signal.h>
#include "keyboard.h"
#include "touchpad.h"

enum { MEDIA_VOLUME_UP = 0, MEDIA_VOLUME_DOWN = 1, MEDIA_MUTE = 7, MEDIA_PLAY = 16 };

static NSString *const dictationApp = @"com.pais.handy";

static void pressCommand(UniChar letter) {
    TISInputSourceRef layout = TISCopyCurrentKeyboardLayoutInputSource();
    int code = keyCodeFor(letter, layout);
    if (layout) CFRelease(layout);
    if (code >= 0) sendKey(code, kCGEventFlagMaskCommand);
}

static void pressMediaKey(int key) {
    for (int down = 1; down >= 0; down--) {
        int state = down ? 0xa : 0xb;
        NSEvent *event = [NSEvent otherEventWithType:NSEventTypeSystemDefined
                                            location:NSZeroPoint
                                       modifierFlags:state << 8
                                           timestamp:0
                                        windowNumber:0
                                             context:nil
                                             subtype:8
                                               data1:key << 16 | state << 8
                                               data2:-1];
        CGEventPost(kCGHIDEventTap, event.CGEvent);
    }
}

pid_t frontApp(void) {
    return NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
}

static void withFrontWindow(void (^use)(AXUIElementRef window)) {
    pid_t pid = frontApp();
    if (!pid) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
      AXUIElementRef app = AXUIElementCreateApplication(pid);
      AXUIElementSetMessagingTimeout(app, 2);
      CFTypeRef window = NULL;
      if (!AXUIElementCopyAttributeValue(app, kAXFocusedWindowAttribute, &window) && window) {
          use(window);
          CFRelease(window);
      }
      CFRelease(app);
    });
}

static void closeWindow(void) {
    withFrontWindow(^(AXUIElementRef window) {
      CFTypeRef button = NULL;
      if (!AXUIElementCopyAttributeValue(window, kAXCloseButtonAttribute, &button) && button) {
          AXUIElementPerformAction(button, kAXPressAction);
          CFRelease(button);
      }
    });
}

static void minimizeWindow(void) {
    withFrontWindow(^(AXUIElementRef window) {
      AXUIElementSetAttributeValue(window, kAXMinimizedAttribute, kCFBooleanTrue);
    });
}

static void toggleDictation(void) {
    NSRunningApplication *running =
        [NSRunningApplication runningApplicationsWithBundleIdentifier:dictationApp].firstObject;
    if (running) {
        if (running.finishedLaunching) kill(running.processIdentifier, SIGUSR2);
        return;
    }
    NSURL *url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:dictationApp];
    if (!url) return;
    NSWorkspaceOpenConfiguration *options = NSWorkspaceOpenConfiguration.configuration;
    options.activates = NO;
    options.arguments = @[ @"--start-hidden", @"--toggle-transcription" ];
    [NSWorkspace.sharedWorkspace openApplicationAtURL:url
                                        configuration:options
                                    completionHandler:nil];
}

static void openApp(void) {
    [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:@(settings.cornerApp)]];
}

void runAction(Action action) {
    @autoreleasepool {
        switch (action) {
            case ACTION_VOLUME_UP:
                pressMediaKey(MEDIA_VOLUME_UP);
                break;
            case ACTION_VOLUME_DOWN:
                pressMediaKey(MEDIA_VOLUME_DOWN);
                break;
            case ACTION_MUTE:
                pressMediaKey(MEDIA_MUTE);
                break;
            case ACTION_PLAY:
                pressMediaKey(MEDIA_PLAY);
                break;
            case ACTION_BRIGHTER:
                changeBrightness(1);
                break;
            case ACTION_DARKER:
                changeBrightness(-1);
                break;
            case ACTION_MIDDLE_CLICK:
                sendMiddleClick();
                break;
            case ACTION_SMART_ZOOM:
                sendSmartZoom();
                break;
            case ACTION_SCREENSHOT:
                sendKey(kVK_ANSI_4, kCGEventFlagMaskCommand | kCGEventFlagMaskShift);
                break;
            case ACTION_NEXT_TAB:
                sendKey(kVK_Tab, kCGEventFlagMaskControl);
                break;
            case ACTION_PREVIOUS_TAB:
                sendKey(kVK_Tab, kCGEventFlagMaskControl | kCGEventFlagMaskShift);
                break;
            case ACTION_NOTIFICATIONS:
                sendKey(kVK_ANSI_N, kCGEventFlagMaskSecondaryFn);
                break;
            case ACTION_CONTROL_CENTER:
                sendKey(kVK_ANSI_C, kCGEventFlagMaskSecondaryFn);
                break;
            case ACTION_SPOTLIGHT:
                sendKey(kVK_Space, kCGEventFlagMaskCommand);
                break;
            case ACTION_UNDO:
                pressCommand('z');
                break;
            case ACTION_PASTE:
                pressCommand('v');
                break;
            case ACTION_CLOSE:
                closeWindow();
                break;
            case ACTION_MINIMIZE:
                minimizeWindow();
                break;
            case ACTION_DICTATE:
                toggleDictation();
                break;
            case ACTION_OPEN_APP:
                openApp();
                break;
            case ACTION_NONE:
            case ACTION_COUNT:
                break;
        }
    }
}
