#ifndef KEYPAD3X4_H
#define KEYPAD3X4_H

#include <Arduino.h>

class Keypad3x4 {
public:
    void begin() {
        for (uint8_t r = 0; r < 4; ++r) {
            pinMode(rowPins[r], INPUT_PULLUP);
        }
        for (uint8_t c = 0; c < 3; ++c) {
            pinMode(colPins[c], INPUT);
        }
    }

    char scan() {
        char raw = 0;
        for (uint8_t c = 0; c < 3; ++c) {
            pinMode(colPins[c], OUTPUT);
            digitalWrite(colPins[c], LOW);
            delayMicroseconds(5);
            for (uint8_t r = 0; r < 4; ++r) {
                if (digitalRead(rowPins[r]) == LOW) {
                    raw = keyMap[r][c];
                }
            }
            pinMode(colPins[c], INPUT);
            if (raw != 0) break;
        }

        uint32_t now = millis();
        if (raw != lastRaw) {
            lastRaw = raw;
            lastChangeMs = now;
        }

        if ((now - lastChangeMs) >= 35 && raw != stableKey) {
            stableKey = raw;
            if (stableKey != 0) {
                return stableKey;
            }
        }
        return 0;
    }

private:
    // Contacts 1..7 left-to-right -> GPIO 1, 2, 42, 41, 40, 47, 21
    // Contact 1=COL1(GPIO1), 2=ROW0(GPIO2), 3=COL0(GPIO42),
    // 4=ROW3(GPIO41), 5=COL2(GPIO40), 6=ROW2(GPIO47), 7=ROW1(GPIO21)
    const uint8_t colPins[3] = {42, 1, 40};
    const uint8_t rowPins[4] = {2, 21, 47, 41};

    const char keyMap[4][3] = {
        {'1', '2', '3'},
        {'4', '5', '6'},
        {'7', '8', '9'},
        {'*', '0', '#'}
    };

    char lastRaw = 0;
    char stableKey = 0;
    uint32_t lastChangeMs = 0;
};

#endif
