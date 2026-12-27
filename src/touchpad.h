#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

#define PAD_WIDTH 155.8
#define PAD_HEIGHT 115.2
#define MM_PER_COUNT (155.8 / 1973.0)
#define MAX_FINGERS 5
#define REPORT_LENGTH 30

typedef struct {
    int id;
    double x, y;
} Finger;

typedef struct {
    Finger finger[MAX_FINGERS];
    int count;
    bool pressed;
    double time;
} Frame;

typedef enum {
    ACTION_NONE,
    ACTION_VOLUME_UP,
    ACTION_VOLUME_DOWN,
    ACTION_MUTE,
    ACTION_BRIGHTER,
    ACTION_DARKER,
    ACTION_MIDDLE_CLICK,
    ACTION_SCREENSHOT,
    ACTION_NEXT_TAB,
    ACTION_PREVIOUS_TAB,
    ACTION_MINIMIZE,
    ACTION_SMART_ZOOM,
    ACTION_OPEN_APP,
    ACTION_NOTIFICATIONS,
    ACTION_SPOTLIGHT,
    ACTION_CONTROL_CENTER,
    ACTION_DICTATE,
    ACTION_CLOSE,
    ACTION_PLAY,
    ACTION_UNDO,
    ACTION_PASTE,
    ACTION_COUNT
} Action;

typedef enum {
    GESTURE_DESKTOPS,
    GESTURE_OVERVIEW,
    GESTURE_TABS,
    GESTURE_MINIMIZE,
    GESTURE_APPS,
    GESTURE_ZOOM,
    GESTURE_SMART_ZOOM,
    GESTURE_MIDDLE_CLICK,
    GESTURE_SCREENSHOT,
    GESTURE_NOTIFICATIONS,
    GESTURE_COUNT
} Gesture;

typedef struct {
    double pointerSpeed, scrollSpeed;
    bool tapToClick, naturalScroll, threeFingerDrag;
    bool enabled[GESTURE_COUNT];
    Action edgeUp[2], edgeDown[2], corner[2], slideFromLeft;
    char cornerApp[1024];
} Settings;

enum { LEFT, RIGHT };
enum { PHASE_NONE = 0, PHASE_BEGAN = 1, PHASE_CHANGED = 2, PHASE_ENDED = 4 };
enum { INERTIA_NONE, INERTIA_BEGAN, INERTIA_CONTINUES, INERTIA_ENDED };
enum { SWIPE_NONE, SWIPE_HORIZONTAL, SWIPE_VERTICAL, SWIPE_PINCH };
enum { DRAWING_START = 1, DRAWING_POINT, DRAWING_END, DRAWING_CANCEL };

extern Settings settings;
extern int heldButton;

bool readReport(const uint8_t *report, long length, double time, Frame *frame);

void handleFrame(const Frame *frame);
void handleTick(double time);
bool gesturesBusy(void);
void releaseEverything(void);

void movePointer(double dx, double dy);
void holdButton(int button, bool down);
void click(int button);
void scrollBy(double dx, double dy, int phase, int inertia);
void startInertia(double speedX, double speedY, double time);
void stopInertia(void);
void continueInertia(double time);
bool inertiaRunning(void);

void drawingReset(void);
void drawingFingersLanded(double time);
bool drawingHandles(const Frame *frame);
void drawingTick(const Frame *last, double time, bool mayStart);
void drawingCancel(void);
bool runRequestedAction(int number, double time, pid_t front);
void listenToPadGriffe(void);

void sendPointer(int dx, int dy);
void sendButton(int button, bool down);
void forgetLastClick(void);
void sendScroll(int dx, int dy, int phase, int inertia);
void sendSwipe(int axis, double offset, double speed, int phase);
void sendZoom(double amount, int phase);
void sendSmartZoom(void);
void sendMiddleClick(void);
void sendKey(uint16_t code, uint64_t flags);
bool sendDrawing(int message, const double *values, int count);
void runAction(Action action);
pid_t frontApp(void);
double now(void);
void writeLog(const char *format, ...) __attribute__((format(printf, 1, 2)));

void openOutput(void);
void changeBrightness(int direction);
void loadSettings(void);
bool pauseRequested(void);
void clearPause(void);
void setStatus(const char *status);
void watchSettings(void (*changed)(void));
void startDevice(void (*frameReceived)(void));
void applyPause(void);
void stopDevice(void);
