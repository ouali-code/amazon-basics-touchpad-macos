#import <Foundation/Foundation.h>
#include "touchpad.h"

#define PREFERENCES CFSTR("local.amazon-touchpad")

Settings settings;

static NSString *const gestureKeys[GESTURE_COUNT] = {
    [GESTURE_DESKTOPS] = @"desktops",
    [GESTURE_OVERVIEW] = @"overview",
    [GESTURE_TABS] = @"tabs",
    [GESTURE_MINIMIZE] = @"minimize",
    [GESTURE_APPS] = @"apps",
    [GESTURE_ZOOM] = @"zoom",
    [GESTURE_SMART_ZOOM] = @"smartZoom",
    [GESTURE_MIDDLE_CLICK] = @"middleClick",
    [GESTURE_SCREENSHOT] = @"screenshot",
    [GESTURE_NOTIFICATIONS] = @"notifications",
};

static id stored(NSString *key, Class type) {
    id value = CFBridgingRelease(CFPreferencesCopyAppValue((__bridge CFStringRef)key, PREFERENCES));
    return [value isKindOfClass:type] ? value : nil;
}

static double readNumber(NSString *key, double missing) {
    NSNumber *number = stored(key, NSNumber.class);
    return number ? number.doubleValue : missing;
}

static NSString *readText(NSString *key, NSString *missing) {
    return stored(key, NSString.class) ?: missing;
}

static double readSpeed(NSString *key) {
    return fmin(fmax(readNumber(key, 1), 0.25), 4);
}

static Action readAction(NSString *key, NSString *missing) {
    NSDictionary *actions = @{
        @"open-app" : @(ACTION_OPEN_APP),
        @"mute" : @(ACTION_MUTE),
        @"handy" : @(ACTION_DICTATE),
        @"screenshot" : @(ACTION_SCREENSHOT),
        @"minimize" : @(ACTION_MINIMIZE),
        @"spotlight" : @(ACTION_SPOTLIGHT),
        @"control-center" : @(ACTION_CONTROL_CENTER),
    };
    return [actions[readText(key, missing)] intValue];
}

static void readEdge(int side, NSString *key, NSString *missing) {
    NSString *choice = readText(key, missing);
    settings.edgeUp[side] = settings.edgeDown[side] = ACTION_NONE;
    if ([choice isEqual:@"volume"]) {
        settings.edgeUp[side] = ACTION_VOLUME_UP;
        settings.edgeDown[side] = ACTION_VOLUME_DOWN;
    } else if ([choice isEqual:@"brightness"]) {
        settings.edgeUp[side] = ACTION_BRIGHTER;
        settings.edgeDown[side] = ACTION_DARKER;
    }
}

static bool systemScrollIsNatural(void) {
    Boolean found = false;
    Boolean natural = CFPreferencesGetAppBooleanValue(
        CFSTR("com.apple.swipescrolldirection"), kCFPreferencesAnyApplication, &found);
    return found ? natural : true;
}

void loadSettings(void) {
    @autoreleasepool {
        CFPreferencesAppSynchronize(PREFERENCES);
        settings.pointerSpeed = readSpeed(@"pointer");
        settings.scrollSpeed = readSpeed(@"scroll");
        settings.tapToClick = readNumber(@"tap", 1);
        settings.threeFingerDrag = readNumber(@"threeFingerDrag", 0);
        settings.naturalScroll = systemScrollIsNatural();
        for (int i = 0; i < GESTURE_COUNT; i++) settings.enabled[i] = readNumber(gestureKeys[i], 1);
        readEdge(LEFT, @"edgeLeft", @"brightness");
        readEdge(RIGHT, @"edgeRight", @"volume");
        settings.corner[LEFT] = readAction(@"cornerLeft", @"open-app");
        settings.corner[RIGHT] = readAction(@"cornerRight", @"mute");
        settings.slideFromLeft = readAction(@"slideLeft", @"spotlight");
        NSString *app = readText(@"cornerApp", @"/System/Applications/Launchpad.app");
        strlcpy(settings.cornerApp, app.fileSystemRepresentation, sizeof settings.cornerApp);
    }
}

bool pauseRequested(void) {
    return readNumber(@"paused", 0);
}

void clearPause(void) {
    CFPreferencesSetAppValue(CFSTR("paused"), NULL, PREFERENCES);
}

void setStatus(const char *status) {
    CFPreferencesSetAppValue(
        CFSTR("status"), status ? (__bridge CFStringRef) @(status) : NULL, PREFERENCES);
    CFPreferencesAppSynchronize(PREFERENCES);
}

static void (*whenChanged)(void);

static void changed(CFNotificationCenterRef center, void *observer, CFNotificationName name,
    const void *object, CFDictionaryRef info) {
    loadSettings();
    whenChanged();
}

void watchSettings(void (*callback)(void)) {
    whenChanged = callback;
    CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(), NULL, changed,
        CFSTR("local.amazon-touchpad.changed"), NULL,
        CFNotificationSuspensionBehaviorDeliverImmediately);
}
