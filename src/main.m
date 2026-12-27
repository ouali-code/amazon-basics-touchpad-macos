#import <Foundation/Foundation.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include "touchpad.h"

static dispatch_source_t timer;
static bool timerRuns;

static void tick(void) {
    handleTick(now());
    if (gesturesBusy()) return;
    dispatch_suspend(timer);
    timerRuns = false;
}

static void startTimer(void) {
    if (timerRuns) return;
    timerRuns = true;
    dispatch_resume(timer);
}

static void createTimer(void) {
    timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(timer, DISPATCH_TIME_NOW, NSEC_PER_SEC / 120, NSEC_PER_MSEC);
    dispatch_source_set_event_handler(timer, ^{
      tick();
    });
}

static void quitCleanlyOn(int number) {
    signal(number, SIG_IGN);
    dispatch_source_t source =
        dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, number, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(source, ^{
      stopDevice();
      exit(0);
    });
    dispatch_resume(source);
    static dispatch_source_t kept[8];
    static int count;
    kept[count++] = source;
}

static void restart(char *program) {
    char path[4096];
    uint32_t size = sizeof path;
    _NSGetExecutablePath(path, &size);
    sleep(3);
    execl(path, program, "--service", NULL);
    exit(3);
}

static void waitForPermissions(char *program, bool service) {
    bool canPost = CGPreflightPostEventAccess();
    bool canListen = IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) == kIOHIDAccessTypeGranted;
    const char *before = getenv("TRACKPAD_PERMISSIONS");
    bool alreadyAsked = before != NULL;
    char current[] = {canPost ? '1' : '0', canListen ? '1' : '0', 0};
    if (!alreadyAsked || strcmp(before, current))
        writeLog("permissions: accessibility=%d input-monitoring=%d", canPost, canListen);
    if (canPost && canListen) return;
    setenv("TRACKPAD_PERMISSIONS", current, true);

    if (!alreadyAsked && !canPost) CGRequestPostEventAccess();
    if (!alreadyAsked && !canListen) IOHIDRequestAccess(kIOHIDRequestTypeListenEvent);
    if (!service) exit(3);
    setStatus("permission");
    restart(program);
}

int main(int argc, char **argv) {
    bool service = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--service"))
            service = true;
        else {
            fprintf(stderr, "usage: trackpad [--service]\n");
            return 2;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    waitForPermissions(argv[0], service);

    openOutput();
    clearPause();
    loadSettings();
    watchSettings(applyPause);
    listenToPadGriffe();
    createTimer();
    startDevice(startTimer);
    quitCleanlyOn(SIGINT);
    quitCleanlyOn(SIGTERM);
    quitCleanlyOn(SIGHUP);
    CFRunLoopRun();
}
