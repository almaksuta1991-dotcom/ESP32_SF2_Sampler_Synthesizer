#pragma once
#include <Arduino.h>
#include "config.h"

#ifdef ENABLE_GUI

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <functional>
#include <vector>
#include <memory>
#include "button.h"
#include "encoder.h"
#include "synth.h"
#include "Keypad3x4.h"
#include "SynthState.h"

// Forward declarations
class LiquidCrystal_I2C;
class TextGUI;
class MenuItem;
class Synth;
class SynthState;

using CustomDrawFn = std::function<void(TextGUI&, LiquidCrystal_I2C&, int, int)>; 

// MenuContext declaration
struct MenuContext {
    std::vector<class MenuItem> items;
    String title;
    int parentIndex = -1;
    int scrollPosition = 0;
};

// MenuItemType enum
enum class MenuItemType {
    SUBMENU,
    ACTION,
    TOGGLE,
    VALUE,
    CUSTOM
};

class MenuItem {
public:
   // enum class MenuItemType { ACTION, VALUE, TOGGLE, SUBMENU, CUSTOM };
    using MenuAction = std::function<void(TextGUI&)>;
    using ValueGetter = std::function<int()>;
    using ValueSetter = std::function<void(int)>;
    using MenuGenerator = std::function<std::vector<MenuItem>()>;

    MenuItem();
    MenuItem(const MenuItem&);
    MenuItem& operator=(const MenuItem&);
    MenuItem(MenuItem&&) noexcept;
    MenuItem& operator=(MenuItem&&) noexcept;
    ~MenuItem();

    static MenuItem Action(const String&, MenuAction);
    static MenuItem Value(const String&, ValueGetter, ValueSetter, int, int, int);
    static MenuItem Toggle(const String&, ValueGetter, ValueSetter);
    static MenuItem Submenu(const String&, MenuGenerator, bool showBusy = false);
    static MenuItem Custom(const String&, std::function<void(TextGUI&, LiquidCrystal_I2C&, int, int)>, MenuAction = nullptr);

    String title;
    MenuItemType type;
    bool showBusy = false;

    union {
        struct {
            ValueGetter getter;
            ValueSetter setter;
            int min, max, step;
        } value;

        struct {
            MenuGenerator generator;
        } submenu;

        struct {
            MenuAction action;
        } command;

        struct {
            std::function<void(TextGUI&, LiquidCrystal_I2C&, int, int)> customDraw;
            MenuAction customAction;
        } custom;
    };

    void destroyCurrent();
    void moveFrom(MenuItem&&);
};



class TextGUI {
public:
    TextGUI(Synth& synthRef, SynthState& state);
    void begin();
    void splash();
    void startMenu();
    void process();
    void draw();
    void fullUpdate();
    void busyMessage(const String& str);
    void beginBusy(const String& str = "WAITING...");
    void beginLoading(const String& str = "LOADING...");
    void endLoading();
    void serviceLoadingProgress(uint8_t progress);
    void endBusy();

    // Navigation methods
    void enterSubmenu(std::vector<MenuItem>&& items, const String& title = "");
    void goBack();
    void refreshCurrentMenu();

    // Access to hardware
    LiquidCrystal_I2C& getDisplay() { return display; }
    Synth& getSynth() { return synth; }

    // Encoder/button handling , they are public so that they can be handled externally
    uint8_t encA;
    uint8_t encB;
    uint8_t btnState;

private:
    bool inited = false;
    Synth& synth;
    SynthState& state;
    MuxEncoder encoder;
    MuxButton button;
    Keypad3x4 keypad;
    char prgDigits[4] = {0, 0, 0, 0};
    uint8_t prgLen = 0;
    uint32_t prgConfirmUntil = 0;
    uint8_t prgConfirmCh = 0;
    uint8_t prgConfirmVal = 0;
    uint8_t getActiveChannel() const;

    LiquidCrystal_I2C display;
    
    bool editingValue = false;
    // Menu state
    std::vector<MenuContext> menuStack;
    int cursorPos = 0;
    bool needsRedraw = true;
    bool displayUpdateInProgress = false;
    int updateTileX = 0;
    int updateTileY = 0;
    bool busy = false;
    

    // Initial menu setup
    std::vector<MenuItem> createRootMenu(SynthState& state);

    // Event handlers
    void onEncoderTurn(int direction);
    void onButtonEvent(MuxButton::btnEvents evt);
    
    // Rendering
    void renderLoadingMeter(uint8_t progress);
    static void loadingPumpThunk(void* ctx, uint8_t progress);
    uint8_t lastLoadingProgress = 0xFF;
    uint32_t lastLoadingRevision = 0;
    uint8_t lastActivityLevels[16] = {0};
    bool activityLevelsValid = false;
    String loadingMessage;

    void renderDisplay();
    void renderMenu();
    void renderStatusBar();
    void flushScreenBuffer();
    void setLine(uint8_t row, const char* text);
    char screenBuf[4][21];
    char prevScreenBuf[4][21];
    unsigned long lastScrollTick = 0;
    int scrollOffset = 0;
    int lastCursorPos = -1;
    size_t lastStackDepth = 0;
    
    // Value adjustment helpers
    void adjustValue(int direction, MenuItem& item);
};

#endif
