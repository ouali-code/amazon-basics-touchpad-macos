#include "keyboard.h"

int keyCodeFor(UniChar letter, TISInputSourceRef layout) {
    CFDataRef data =
        layout ? TISGetInputSourceProperty(layout, kTISPropertyUnicodeKeyLayoutData) : NULL;
    if (!data) return -1;
    const UCKeyboardLayout *keys = (const UCKeyboardLayout *)CFDataGetBytePtr(data);
    for (int code = 0; code < 128; code++) {
        UInt32 deadKeys = 0;
        UniCharCount length = 0;
        UniChar text[4];
        OSStatus error = UCKeyTranslate(keys, code, kUCKeyActionDown, cmdKey >> 8, LMGetKbdType(),
            kUCKeyTranslateNoDeadKeysMask, &deadKeys, 4, &length, text);
        if (!error && length == 1 && text[0] == letter) return code;
    }
    return -1;
}
