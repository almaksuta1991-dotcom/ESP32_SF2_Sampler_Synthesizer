#include "config.h"

#ifdef ENABLE_GUI

#include "TextGUI.h"
#include "LoadingProgress.h"
#include "MenuStructure.h"
#include <SPI.h>
#include <functional>
#include <new> 
#include <Wire.h>


MenuItem::MenuItem() {
    type = MenuItemType::ACTION;
    new (&command.action) MenuAction(nullptr);
}

MenuItem::MenuItem(MenuItem&& other) noexcept {
    moveFrom(std::move(other));
}


// Copy constructor
MenuItem::MenuItem(const MenuItem& other) {
    title = other.title;
    type = other.type;
    showBusy = other.showBusy;
    switch (type) {
        case MenuItemType::VALUE:
        case MenuItemType::TOGGLE:
            new (&value.getter) ValueGetter(other.value.getter);
            new (&value.setter) ValueSetter(other.value.setter);
            value.min = other.value.min;
            value.max = other.value.max;
            value.step = other.value.step;
            break;
        case MenuItemType::SUBMENU:
            new (&submenu.generator) MenuGenerator(other.submenu.generator);
            break;
        case MenuItemType::ACTION:
            new (&command.action) MenuAction(other.command.action);
            break;
        case MenuItemType::CUSTOM:
            new (&custom.customDraw) decltype(custom.customDraw)(other.custom.customDraw);
            new (&custom.customAction) MenuAction(other.custom.customAction);
            break;
    }
}



// Copy assignment operator
MenuItem& MenuItem::operator=(const MenuItem& other) {
    if (this != &other) {
        destroyCurrent();
        new (this) MenuItem(other);
    }
    return *this;
}
// Move -"-
MenuItem& MenuItem::operator=(MenuItem&& other) noexcept {
    if (this != &other) {
        destroyCurrent();
        moveFrom(std::move(other));
    }
    return *this;
}


MenuItem::~MenuItem() {
    destroyCurrent();
}

void MenuItem::destroyCurrent() {
    switch (type) {
        case MenuItemType::VALUE:
        case MenuItemType::TOGGLE:
            value.getter.~ValueGetter();
            value.setter.~ValueSetter();
            break;
        case MenuItemType::SUBMENU:
            submenu.generator.~MenuGenerator();
            break;
        case MenuItemType::ACTION:
            command.action.~MenuAction();
            break;
        case MenuItemType::CUSTOM: 
            custom.customDraw.~CustomDrawFn();
            custom.customAction.~MenuAction();
            break;
    }
}



void MenuItem::moveFrom(MenuItem&& other) {
    title = std::move(other.title);
    type = other.type;
    showBusy = other.showBusy;

    switch (type) {
        case MenuItemType::VALUE:
        case MenuItemType::TOGGLE:
            new (&value.getter) ValueGetter(std::move(other.value.getter));
            new (&value.setter) ValueSetter(std::move(other.value.setter));
            value.min = other.value.min;
            value.max = other.value.max;
            value.step = other.value.step;
            break;
        case MenuItemType::SUBMENU:
            new (&submenu.generator) MenuGenerator(std::move(other.submenu.generator));
            break;
        case MenuItemType::ACTION:
            new (&command.action) MenuAction(std::move(other.command.action));
            break;
        case MenuItemType::CUSTOM:
            new (&custom.customDraw) decltype(custom.customDraw)(std::move(other.custom.customDraw));
            new (&custom.customAction) MenuAction(std::move(other.custom.customAction));
            break;
    }

    // Safe fallback for moved-from
    other.type = MenuItemType::ACTION;
    new (&other.command.action) MenuAction(nullptr);
}


// Factory methods
MenuItem MenuItem::Submenu(const String& title, MenuGenerator generator, bool showBusy) {
    MenuItem item{};
    item.title = title;
    item.type = MenuItemType::SUBMENU;
    item.showBusy = showBusy;
    new (&item.submenu.generator) MenuGenerator(std::move(generator));
    return item;
}

MenuItem MenuItem::Action(const String& title, MenuAction action) {
    MenuItem item{};
    item.title = title;
    item.type = MenuItemType::ACTION;
    new (&item.command.action) MenuAction(std::move(action));
    return item;
}

MenuItem MenuItem::Toggle(const String& title, ValueGetter getter, ValueSetter setter) {
    MenuItem item;
    item.title = title;
    item.type = MenuItemType::TOGGLE;

    new (&item.value.getter) ValueGetter(std::move(getter));
    new (&item.value.setter) ValueSetter(std::move(setter));

    item.value.min = 0;
    item.value.max = 1;
    item.value.step = 1;

    return item;
}

MenuItem MenuItem::Value(const String& title, ValueGetter getter, ValueSetter setter,
                         int min, int max, int step) {
    MenuItem item;
    item.title = title;
    item.type = MenuItemType::VALUE;

    // Proper placement new construction for std::function inside union
    new (&item.value.getter) ValueGetter(std::move(getter));
    new (&item.value.setter) ValueSetter(std::move(setter));

    item.value.min = min;
    item.value.max = max;
    item.value.step = step;

    return item;
}


MenuItem MenuItem::Custom(const String& title, 
                        std::function<void(TextGUI&, LiquidCrystal_I2C&, int, int)> drawFn,
                        MenuAction action) {
    MenuItem item{};
    item.title = title;
    item.type = MenuItemType::CUSTOM;
    new (&item.custom.customDraw) decltype(item.custom.customDraw)(std::move(drawFn));
    if (action) {
        new (&item.custom.customAction) MenuAction(std::move(action));
    }
    return item;
}

// ==============================================================================================================================================================

TextGUI::TextGUI(Synth& synthRef, SynthState& stateRef) :
    synth(synthRef)
  , state(stateRef)
  , display(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS)
  , encA(0), encB(0), btnState(0)
{
    for (int r = 0; r < 4; ++r) {
        memset(screenBuf[r], ' ', 20);
        screenBuf[r][20] = '\0';
        memset(prevScreenBuf[r], 0, 21);
    }
}

void TextGUI::begin() {
    pinMode(ENC0_A_PIN, SIG_INPUT_MODE);
    pinMode(ENC0_B_PIN, SIG_INPUT_MODE);
    pinMode(BTN0_PIN, SIG_INPUT_MODE);

    Wire.begin(DISPLAY_SDA, DISPLAY_SCL);
    Wire.setClock(100000);
    display.init();
    display.backlight();

    uint8_t barGlyph[8];
    for (uint8_t lvl = 1; lvl <= 7; ++lvl) {
        for (uint8_t row = 0; row < 8; ++row) {
            barGlyph[row] = (row >= (8 - lvl)) ? 0x1F : 0x00;
        }
        display.createChar(lvl, barGlyph);
    }
    uint8_t idleGlyph[8] = {0, 0, 0, 0, 0, 0, 0, 0x04};
    display.createChar(0, idleGlyph);

    keypad.begin();
    display.clear();
    inited = true;
}

void TextGUI::startMenu() {
    if (!inited) return;
    encoder.bind(0, &encA, &encB, [this](int, int dir) {
        this->onEncoderTurn(dir);
    }, MuxEncoder::MODE_QUAD_STEP);
    button.bind(0, &btnState, [this](int, MuxButton::btnEvents evt) {
        this->onButtonEvent(evt);
    });
    enterSubmenu(MenuStructure::createRootMenu(synth, state), "MAIN MENU");
}

uint8_t TextGUI::getActiveChannel() const {
    for (int i = (int)menuStack.size() - 1; i >= 0; --i) {
        if (menuStack[i].title.startsWith("CH ")) {
            int chNum = menuStack[i].title.substring(3).toInt();
            if (chNum >= 1 && chNum <= 16) {
                return (uint8_t)(chNum - 1);
            }
        }
    }
    return 0;
}

void TextGUI::process() {
    if (busy) return;
    encoder.process();
    button.process();

    if (prgConfirmUntil != 0 && (int32_t)(millis() - prgConfirmUntil) >= 0) {
        prgConfirmUntil = 0;
        needsRedraw = true;
    }

    char key = keypad.scan();
    if (key != 0) {
        if (key >= '0' && key <= '9') {
            prgConfirmUntil = 0;
            if (prgLen < 3) {
                prgDigits[prgLen++] = key;
                prgDigits[prgLen] = '\0';
            } else {
                prgDigits[0] = key;
                prgDigits[1] = '\0';
                prgLen = 1;
            }
            needsRedraw = true;
        } else if (key == '*') {
            prgConfirmUntil = 0;
            if (prgLen > 0) {
                prgLen = 0;
                prgDigits[0] = '\0';
                needsRedraw = true;
            }
        } else if (key == '#') {
            if (prgLen > 0) {
                int val = atoi(prgDigits);
                if (val > 127) val = 127;
                if (val < 0) val = 0;
                uint8_t ch = getActiveChannel();
                uint8_t prog = (uint8_t)val;
                synth.channels[ch].wantProgram = prog;
                synth.programChange(ch, prog);
                prgLen = 0;
                prgDigits[0] = '\0';
                prgConfirmCh = ch;
                prgConfirmVal = prog;
                prgConfirmUntil = millis() + 1200;
                if (!menuStack.empty()) { auto& it = menuStack.back().items; String pfx = String(prog) + ": "; for (int i = 0; i < (int)it.size(); ++i) { if (it.at(i).title.startsWith(pfx)) { cursorPos = i; editingValue = false; break; } } }
                needsRedraw = true;
            }
        }
    }
}

void TextGUI::draw() {
    if (busy || !inited) return;

    const uint32_t loadingRevision = LoadingProgress::getRevision();
    if (loadingRevision != lastLoadingRevision) {
        lastLoadingRevision = loadingRevision;
        lastLoadingProgress = LoadingProgress::isActive() ? LoadingProgress::get() : 0xFF;
        needsRedraw = true;
    }

    if (!LoadingProgress::isActive()) {
        char activity[49];
        synth.getActivityString(activity);
        bool activityChanged = !activityLevelsValid;
        for (int i = 0; i < 16; ++i) {
            uint8_t level = (uint8_t)activity[i * 3 + 2] - 0x81;
            if (level > 7) level = 7;
            if (!activityLevelsValid || level != lastActivityLevels[i]) {
                lastActivityLevels[i] = level;
                activityChanged = true;
            }
        }
        activityLevelsValid = true;
        if (activityChanged) needsRedraw = true;
    }

    unsigned long now = millis();
    if (now - lastScrollTick >= 500) {
        lastScrollTick = now;
        scrollOffset++;
        needsRedraw = true;
    }

    if (needsRedraw) {
        renderDisplay();
        needsRedraw = false;
    }
}

void TextGUI::setLine(uint8_t row, const char* text) {
    if (row >= 4) return;
    int len = strlen(text);
    for (int i = 0; i < 20; ++i) {
        screenBuf[row][i] = (i < len) ? text[i] : ' ';
    }
    screenBuf[row][20] = '\0';
}

void TextGUI::flushScreenBuffer() {
    if (!inited) return;
    for (uint8_t r = 0; r < 4; ++r) {
        int c = 0;
        while (c < 20) {
            if (screenBuf[r][c] != prevScreenBuf[r][c]) {
                display.setCursor(c, r);
                while (c < 20 && screenBuf[r][c] != prevScreenBuf[r][c]) {
                    char ch = screenBuf[r][c];
                    display.write((uint8_t)ch);
                    prevScreenBuf[r][c] = ch;
                    c++;
                }
            } else {
                c++;
            }
        }
    }
}

void TextGUI::renderDisplay() {
    renderMenu();
    renderStatusBar();
    flushScreenBuffer();
}

void TextGUI::fullUpdate() {
    if (!inited) return;
    for (int r = 0; r < 4; ++r) {
        memset(prevScreenBuf[r], 0, 21);
    }
    renderDisplay();
}

void TextGUI::renderMenu() {
    if (menuStack.empty()) {
        setLine(0, "NO MENU");
        setLine(1, "");
        setLine(2, "");
        return;
    }

    auto& ctx = menuStack.back();
    const int totalItems = (int)ctx.items.size();
    const int visibleRows = 3;

    if (cursorPos != lastCursorPos || menuStack.size() != lastStackDepth) {
        lastCursorPos = cursorPos;
        lastStackDepth = menuStack.size();
        scrollOffset = 0;
        lastScrollTick = millis();
    }

    if (cursorPos < ctx.scrollPosition) {
        ctx.scrollPosition = cursorPos;
    } else if (cursorPos >= ctx.scrollPosition + visibleRows) {
        ctx.scrollPosition = cursorPos - visibleRows + 1;
    }

    for (int row = 0; row < visibleRows; ++row) {
        int idx = ctx.scrollPosition + row;
        if (idx >= totalItems) {
            setLine(row, "");
            continue;
        }

        const auto& item = ctx.items[idx];
        bool isSelected = (idx == cursorPos);
        char prefix = isSelected ? (editingValue ? '*' : '>') : ' ';

        String valStr = "";
        if (item.type == MenuItemType::VALUE && item.value.getter) {
            valStr = String(item.value.getter());
        } else if (item.type == MenuItemType::TOGGLE && item.value.getter) {
            valStr = item.value.getter() ? "ON" : "OFF";
        } else if (item.type == MenuItemType::SUBMENU) {
            valStr = ">";
        }

        int rightReserve = valStr.length() > 0 ? (valStr.length() + 1) : 0;
        int availTitleWidth = 19 - rightReserve;
        if (availTitleWidth < 4) availTitleWidth = 4;

        String title = item.title;
        if ((int)title.length() > availTitleWidth) {
            if (isSelected) {
                String padded = title + "   ";
                int maxShift = padded.length();
                int shift = ((scrollOffset / 6) % ((maxShift + availTitleWidth - 1) / availTitleWidth)) * availTitleWidth;
                String rotated = padded.substring(shift) + padded.substring(0, shift);
                title = rotated.substring(0, availTitleWidth);
            } else {
                title = title.substring(0, availTitleWidth);
            }
        }

        char line[21];
        memset(line, ' ', 20);
        line[20] = '\0';
        line[0] = prefix;

        for (int i = 0; i < (int)title.length() && (1 + i) < 20; ++i) {
            line[1 + i] = title[i];
        }

        if (valStr.length() > 0) {
            int startCol = 20 - (int)valStr.length();
            if (startCol < 1) startCol = 1;
            for (int i = 0; i < (int)valStr.length() && (startCol + i) < 20; ++i) {
                line[startCol + i] = valStr[i];
            }
        }

        setLine(row, line);
    }
}

void TextGUI::renderStatusBar() {
    char line[21];
    memset(line, ' ', 20);
    line[20] = '\0';

    if (prgLen > 0) {
        uint8_t ch = getActiveChannel() + 1;
        char buf[21];
        snprintf(buf, sizeof(buf), "PRG CH%02u: %s_", ch, prgDigits);
        size_t len = strlen(buf);
        if (len > 20) len = 20;
        memcpy(line, buf, len);
    } else if (prgConfirmUntil != 0) {
        char buf[21];
        snprintf(buf, sizeof(buf), "CH%02u PRG: %03u OK", (unsigned)(prgConfirmCh + 1), (unsigned)prgConfirmVal);
        size_t len = strlen(buf);
        if (len > 20) len = 20;
        memcpy(line, buf, len);
    } else if (lastLoadingProgress != 0xFF) {
        uint8_t pct = lastLoadingProgress;
        if (pct > 100) pct = 100;
        char label[8];
        snprintf(label, sizeof(label), "%3u%%", pct);
        int filled = (pct * 15 + 50) / 100;
        for (int i = 0; i < 15; ++i) {
            line[i] = (i < filled) ? (char)0xFF : '-';
        }
        memcpy(line + 16, label, 4);
    } else if (activityLevelsValid) {
        for (int ch = 0; ch < 16; ++ch) {
            uint8_t lvl = lastActivityLevels[ch];
            line[2 + ch] = (lvl > 0) ? (char)lvl : '.';
        }
    } else {
        memcpy(line + 4, "SF2 SYNTH READY", 15);
    }

    setLine(3, line);
}

void TextGUI::busyMessage(const String& message) {
    if (!inited) return;
    setLine(0, "=== PLEASE WAIT ===");
    String line1 = message.length() > 20 ? message.substring(0, 20) : message;
    String line2 = message.length() > 20 ? message.substring(20, 40) : "";
    setLine(1, line1.c_str());
    setLine(2, line2.c_str());
    setLine(3, "                    ");
    fullUpdate();
}

void TextGUI::beginLoading(const String& str) {
    if (!inited) return;
    busy = true;
    String msg = str.length() > 0 ? str : String("LOADING SF2...");
    setLine(0, "=== LOADING SF2 ===");
    setLine(1, msg.c_str());
    setLine(2, "");
    setLine(3, "---------------   0%");
    fullUpdate();
}

void TextGUI::endLoading() {
    if (!inited) return;
    busy = false;
    lastLoadingProgress = 0xFF;
    lastLoadingRevision = LoadingProgress::getRevision();
    fullUpdate();
}

void TextGUI::loadingPumpThunk(void* ctx, uint8_t pct) {
    if (!ctx) return;
    auto* self = static_cast<TextGUI*>(ctx);
    if (!self->inited) return;
    if (pct > 100) pct = 100;
    char line[21];
    memset(line, ' ', 20);
    line[20] = '\0';
    int filled = (pct * 15 + 50) / 100;
    for (int i = 0; i < 15; ++i) {
        line[i] = (i < filled) ? (char)0xFF : '-';
    }
    char label[8];
    snprintf(label, sizeof(label), "%3u%%", pct);
    memcpy(line + 16, label, 4);
    self->setLine(3, line);
    self->flushScreenBuffer();
}

void TextGUI::onEncoderTurn(int direction) {
    if (menuStack.empty()) return;
    
    auto& current = menuStack.back();
    if (current.items.empty()) return;
    
    // Handle value adjustment for value-type items
    if (cursorPos >= 0 && cursorPos < current.items.size()) {
        auto& item = current.items[cursorPos];
        if (item.type == MenuItemType::VALUE && editingValue) {
            adjustValue(direction, item);
            return;
        }
    }
    
    // Regular navigation
    cursorPos = constrain(cursorPos + direction, 0, static_cast<int>(current.items.size()) - 1);
    
    // Update scroll position if needed
    if (cursorPos < current.scrollPosition) {
        current.scrollPosition = cursorPos;
    } else if (cursorPos >= current.scrollPosition + 6) {
        current.scrollPosition = cursorPos - 5;
    }
    
    if (!current.items.empty()) {
        auto& sel = current.items.at(cursorPos);
        if (sel.type == MenuItemType::ACTION && sel.command.action && sel.title.length() >= 3 && isdigit((unsigned char)sel.title.charAt(0)) && sel.title.indexOf(": ") > 0) {
            sel.command.action(*this);
        }
    }
    needsRedraw = true;
}

void TextGUI::adjustValue(int direction, MenuItem& item) {
    if (item.type != MenuItemType::VALUE || !item.value.setter) return;
    
    int current = item.value.getter();
    int newValue = current + (direction * item.value.step);
    newValue = constrain(newValue, item.value.min, item.value.max);
    
    if (newValue != current) {
        item.value.setter(newValue);
        needsRedraw = true;
        ESP_LOGI("TextGUI", "Value adjusted to: %d :", newValue);
    }

    ESP_LOGI("TextGUI", "New value: %d current %d max %d min %d", newValue, current, item.value.max, item.value.min);
}



void TextGUI::enterSubmenu(std::vector<MenuItem>&& items, const String& title) {
    MenuContext newContext;
    newContext.items = std::move(items);
    newContext.title = title;
    newContext.parentIndex = menuStack.empty() ? -1 : menuStack.size() - 1;
    menuStack.push_back(std::move(newContext));
    cursorPos = 0;
    scrollOffset = 0;
    needsRedraw = true;
}

void TextGUI::beginBusy(const String& str) {
    busy = true;
    busyMessage(str);
}

void TextGUI::serviceLoadingProgress(uint8_t progress) {
    if (!inited || progress == lastLoadingProgress) return;
    lastLoadingProgress = progress;
    setLine(0, "");
    setLine(1, loadingMessage.c_str());
    char bar[21];
    int filled = (progress * 14) / 100;
    if (filled > 14) filled = 14;
    bar[0] = '[';
    for (int i = 0; i < 14; ++i) {
        bar[i + 1] = (i < filled) ? '=' : ' ';
    }
    bar[15] = ']';
    snprintf(bar + 16, 5, "%3u%%", (unsigned)progress);
    setLine(2, bar);
    setLine(3, "");
    flushScreenBuffer();
}

void TextGUI::endBusy() {
    busy = false;
    needsRedraw = true;
}

void TextGUI::goBack() {
    if (menuStack.size() > 1) {
        menuStack.pop_back();
        cursorPos = menuStack.back().scrollPosition;
        scrollOffset = 0;
        needsRedraw = true;
    }
}

void TextGUI::refreshCurrentMenu() {
    if (!menuStack.empty() && !menuStack.back().items.empty()) {
        auto& current = menuStack.back();
        if (current.items[0].type == MenuItemType::SUBMENU && current.items[0].submenu.generator) {
            current.items = current.items[0].submenu.generator();
            needsRedraw = true;
        }
    }
}

void TextGUI::onButtonEvent(MuxButton::btnEvents evt) {
    if (menuStack.empty()) return;

    auto& current = menuStack.back();
    if (cursorPos < 0 || cursorPos >= (int)current.items.size()) return;

    auto& item = current.items[cursorPos];

    if (evt == MuxButton::EVENT_CLICK) {
        switch (item.type) {
            case MenuItemType::SUBMENU:
                if (item.submenu.generator) {
                    const bool showBusy = item.showBusy;
                    if (showBusy) beginBusy("SCANNING...");
                    auto items = item.submenu.generator();
                    enterSubmenu(std::move(items), item.title);
                    if (showBusy) endBusy();
                }
                break;

            case MenuItemType::ACTION:
                if (item.command.action) {
                    item.command.action(*this);
                }
                break;

            case MenuItemType::TOGGLE:
                item.value.setter(!item.value.getter());
                needsRedraw = true;
                break;

            case MenuItemType::VALUE:
                editingValue = !editingValue;
                needsRedraw = true;
                break;

            case MenuItemType::CUSTOM:
                if (item.custom.customAction) {
                    item.custom.customAction(*this);
                }
                break;

            default:
                break;
        }
    } else if (evt == MuxButton::EVENT_LONGPRESS) {
        goBack();
    }
}

#endif
