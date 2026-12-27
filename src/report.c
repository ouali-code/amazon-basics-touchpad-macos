#include "touchpad.h"
#include <string.h>

bool readReport(const uint8_t *report, long length, double time, Frame *frame) {
    static bool reportsConfidence;
    if (length < REPORT_LENGTH || report[0] != 4) return false;

    memset(frame, 0, sizeof *frame);
    frame->time = time;
    frame->pressed = report[29] & 1;
    for (int i = 0; i < MAX_FINGERS; i++) {
        const uint8_t *bytes = report + 1 + i * 5;
        bool confident = bytes[0] & 1;
        bool touching = bytes[0] & 2;
        if (confident) reportsConfidence = true;
        if (!touching || (reportsConfidence && !confident)) continue;
        frame->finger[frame->count++] = (Finger){
            .id = (bytes[0] >> 2) & 7,
            .x = (bytes[1] | bytes[2] << 8) * MM_PER_COUNT,
            .y = (bytes[3] | bytes[4] << 8) * MM_PER_COUNT,
        };
    }
    return true;
}
