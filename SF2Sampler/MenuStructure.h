#pragma once
#ifdef ENABLE_GUI

#include "CONFIG.H"
#include "TEXTGUI.H"
#include <FS.h>
#include <SD_MMC.h>
#include <LittleFS.h>
#include "SYNTH.H"
#include "TLVSTORAGE.H"
#include "FX_REVERB.H"
#include "FX_DELAY.H"
#include "FX_CHORUS.H"

namespace MenuStructure {

static std::vector<MenuItem> withFallback(std::vector<MenuItem> items) {
    if (items.empty()) {
        items.push_back(MenuItem::Action("(EMPTY)", [](TextGUI&) { }));
    }
    return items;
}

inline bool endsWithIgnoreCase(const String& str, const String& suffix) {
    if (str.length() < suffix.length()) return false;
    return str.substring(str.length() - suffix.length()).equalsIgnoreCase(suffix);
}

static MenuItem createFileBrowserMenu(Synth& synth, fs::FS& fs, const String& path, FileSystemType type, const String& label) {
    // These callbacks outlive this function call. Capture stable object pointers
    // by value instead of capturing reference parameters by reference.
    Synth* synthPtr = &synth;
    fs::FS* fsPtr = &fs;

    return MenuItem::Submenu("" + label, [=]() {
        std::vector<MenuItem> items;
        File dir = fsPtr->open(path);

        if (!dir || !dir.isDirectory()) {
            if (dir) dir.close();
            return items;
        }

        for (;;) {
            File entry = dir.openNextFile();
            if (!entry) break;

            // Copy everything needed from the directory entry before closing
            // its file handle. This keeps SD_MMC's open-file count bounded and
            // makes repeated browsing deterministic.
            const bool isDir = entry.isDirectory();
            String entryName = entry.name();
            entry.close();

            String fullPath = entryName;
            if (!entryName.startsWith("/")) {
                fullPath = path + "/" + entryName;
            }
            fullPath.replace("//", "/");

            if (isDir) {
                // Lazy browsing: every directory is visible immediately; its
                // contents are enumerated only after the user enters it.
                String childLabel = fullPath.substring(fullPath.lastIndexOf("/") + 1);
                items.push_back(createFileBrowserMenu(*synthPtr, *fsPtr, fullPath, type, childLabel));
            } else if (endsWithIgnoreCase(entryName, ".SF2")) {
                String fileLabel = entryName.substring(entryName.lastIndexOf("/") + 1);
                items.push_back(MenuItem::Action(fileLabel, [=](TextGUI& gui) {
                    synthPtr->setFileSystem(type);
                    gui.beginLoading("LOADING SF2...");
                    synthPtr->loadSf2File(fullPath.c_str());
                    gui.endLoading();
                }));
            }
        }

        dir.close();
        return withFallback(items);
    }, true);
}

static MenuItem createProgramMenu(Synth& synth, uint8_t channel) {
    struct ProgramEntry {
        uint16_t bank;
        uint8_t program;
        String name;
    };

    auto& parser = synth.parser;

    std::map<uint8_t, std::vector<ProgramEntry>> melodic, sfx, sfxkits, drums;

    for (const auto& p : parser.getPresets()) {
        ProgramEntry entry{ p.bank, (uint8_t)p.program, p.name };
        uint8_t msb = p.bank >> 7;

        if (msb == 0x7F || p.bank == 128)   drums[p.program].push_back(entry);
        else if (msb == 0x7E)               sfxkits[p.program].push_back(entry);
        else if (msb == 0x40)               sfx[p.program].push_back(entry);
        else                                melodic[p.program].push_back(entry);
    }

    return MenuItem::Submenu("PROGRAM", [=, &synth]() {
        uint8_t ch = channel;  // capture as local value

        auto makeGroup = [&](const char* title, const auto& group) -> MenuItem {
            return MenuItem::Submenu(title, [=, &synth]() {
                std::vector<MenuItem> items;
                for (const auto& [program, variants] : group) {
                    if (variants.size() == 1) {
                        const auto& e = variants[0];
                        auto& chRef = synth.channels[ch];

                        bool isActive = (chRef.program == e.program) && (chRef.getBank() == e.bank);
                        String label = String(e.program) + ": " + e.name + (isActive ? " *" : "");

                        items.emplace_back(MenuItem::Action(label, [=, &synth](TextGUI&) {
                            auto& chRef = synth.channels[ch];
                            chRef.wantProgram = e.program;
                            chRef.wantBankMSB = (e.bank >> 7) & 0x7F;
                            chRef.wantBankLSB = e.bank & 0x7F;
                            synth.programChange(ch, e.program);
                        }));
                    } else {
                        String baseLabel = String(program) + ": " + variants[0].name;

                        items.emplace_back(MenuItem::Submenu(baseLabel, [=, &synth]() {
                            std::vector<MenuItem> subitems;
                            for (const auto& e : variants) {
                                auto& chRef = synth.channels[ch];
                                bool isActive = (chRef.program == e.program) && (chRef.getBank() == e.bank);
                                String label = "BANK " + String(e.bank) + (isActive ? " +" : "");

                                subitems.emplace_back(MenuItem::Action(label, [=, &synth](TextGUI&) {
                                    auto& chRef = synth.channels[ch];
                                    chRef.wantProgram = e.program;
                                    chRef.wantBankMSB = (e.bank >> 7) & 0x7F;
                                    chRef.wantBankLSB = e.bank & 0x7F;
                                    synth.programChange(ch, e.program);
                                }));
                            }
                            return subitems;
                        }));
                    }
                }
                return withFallback(items);
            });
        };

        return std::vector<MenuItem>{
            makeGroup("MELODIC", melodic),
            makeGroup("SFX", sfx),
            makeGroup("SFX KITS", sfxkits),
            makeGroup("DRUMS", drums)
        };
    });
}



static MenuItem createLoadBankMenu(Synth& synth) {
    return MenuItem::Submenu("LOAD BANK", [=, &synth]() {
        return std::vector<MenuItem>{
            createFileBrowserMenu(synth, SD_MMC, "/", FileSystemType::SD, "SD CARD"),
            createFileBrowserMenu(synth, LittleFS, "/", FileSystemType::LITTLEFS, "INTERNAL")
        };
    });
}



#ifdef ENABLE_REVERB
// Reverb Menu (matches your FxReverb implementation)
std::vector<MenuItem> createReverbMenu(SynthState& state) {
    return {
        MenuItem::Toggle("ENABLED",
            [&state]() { return state.reverb.getLevel() > 0.0f; },
            [&state](int v) { state.reverb.setLevel(v ? 1.0f : 0.0f); }),
            
        MenuItem::Value("LEVEL",
            [&state]() { return (int)(state.reverb.getLevel() * 100.0f); },
            [&state](int v) { state.reverb.setLevel(((float)v + 0.5f) / 100.0f); }, 
            0 , 100 , 1  ),
            
        MenuItem::Value("TIME",
            [&state]() { return (int)(state.reverb.getTimeRaw() * 100.0f); }, 
            [&state](int v) { state.reverb.setTime( ((float)v + 0.5f) / 100.0f ); },
            1, 100, 1), 
            
        MenuItem::Value("DAMPING",
            [&state]() { return (int)(state.reverb.getDamping() * 100); },
            [&state](int v) { state.reverb.setDamping(((float)v + 0.5f) / 100.0f); },
            1, 100, 1), 
            
        MenuItem::Value("PRE-DELAY",
            [&state]() { return (int)state.reverb.getPreDelayTime(); }, // ms
            [&state](int v) { state.reverb.setPreDelayTime(((float)v + 0.5f)); },
            0, MAX_PREDELAY_MS, 5) 
    };
}
#endif

#ifdef ENABLE_CHORUS
// Chorus Menu (matches FxChorus)
std::vector<MenuItem> createChorusMenu(SynthState& state) {
    return {
        MenuItem::Toggle("ENABLED",
            [&state]() { return state.chorus.getDepth() > 0.0f; },
            [&state](int v) { state.chorus.setDepth(v ? 0.002f : 0.0f); }),
            
        MenuItem::Value("RATE (HZ)",
            [&state]() { return (int)(state.chorus.getLfoFreq() * 10); },
            [&state](int v) { state.chorus.setLfoFreq(((float)v + 0.5f) / 10.0f); },
            1, 50, 1), // 0.1-5.0Hz
            
        MenuItem::Value("DEPTH",
            [&state]() { return (int)(state.chorus.getDepth() * 1000); }, // 0.001-0.020
            [&state](int v) { state.chorus.setDepth(((float)v + 0.5f) / 1000.0f); },
            1, 20, 1),
            
        MenuItem::Value("DELAY (MS)",
            [&state]() { return (int)(state.chorus.getBaseDelay() * 1000); },
            [&state](int v) { state.chorus.setBaseDelay(((float)v + 0.5f) / 1000.0f); },
            1, 50, 1) // 1-50ms
    };
}
#endif

#ifdef ENABLE_DELAY
// Delay Menu (matches FxDelay)
std::vector<MenuItem> createDelayMenu(SynthState& state) {
    return {
        MenuItem::Toggle("ENABLED",
            [&state]() { return state.delayfx.getFeedback() > 0.0f; },
            [&state](int v) { state.delayfx.setFeedback(v ? 0.2f : 0.0f); }),
            
        MenuItem::Value("FEEDBACK",
            [&state]() { return (int)(state.delayfx.getFeedback() * 100); },
            [&state](int v) { state.delayfx.setFeedback((float)(v + 0.5f) / 100.0f); }),
            0, 100,1),
            
        MenuItem::Value("TIME (MS)",
            [&state]() { return (int)(state.delayfx.getDelayTime() * 1000); },
            [&state](int v) { state.delayfx.setCustomLength((float)(v + 0.5f) / 1000.0f); },
            1, 1000, 10), // 1-1000ms
            
        MenuItem::Option("MODE",
            {"NORMAL", "PINGPONG"},
            [&state]() { return (int)state.delayfx.getMode(); },
            [&state](int v) { state.delayfx.setMode(static_cast<DelayMode>(v)); })
    };
}
#endif

// Channel Menu
std::vector<MenuItem> createChannelMenu(Synth& synth, uint8_t channelIdx) {
    return {
        MenuStructure::createProgramMenu(synth, channelIdx),

        MenuItem::Value("VOLUME",
            [&synth, channelIdx]() { return synth.channels[channelIdx].volume * 100.0f; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].volume = (float)(v + 0.5f) / 100.0f; }, 
            0, 100, 5),
            
        MenuItem::Value("PAN",
            [&synth, channelIdx]() { return synth.channels[channelIdx].pan * 100.0f; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].pan = (float)(v + 0.5f) / 100.0f; },
            0, 100, 1),

        MenuItem::Value("CHORUS SEND",
            [&synth, channelIdx]() { return synth.channels[channelIdx].chorusSend * 100.0f; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].chorusSend = (float)(v + 0.5f) / 100.0f; },
            0, 100, 1),

        MenuItem::Value("REVERB SEND",
            [&synth, channelIdx]() { return synth.channels[channelIdx].reverbSend * 100.0f; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].reverbSend = (float)(v + 0.5f) / 100.0f; },
            0, 100, 1),

        MenuItem::Value("DELAY SEND",
            [&synth, channelIdx]() { return synth.channels[channelIdx].delaySend * 100.0f; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].delaySend = (float)(v + 0.5f) / 100.0f; },
            0, 100, 1),

          
        MenuItem::Value("CUTOFF (HZ)",
            [&synth, channelIdx]() { return synth.channels[channelIdx].filterCutoff ; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].filterCutoff =  (int)(v + 0.5f); synth.channels[channelIdx].recalcFilter(); },
            CH_FILTER_MIN_FREQ, CH_FILTER_MAX_FREQ, 50),
        
        MenuItem::Value("RESONANCE",
            [&synth, channelIdx]() { return synth.channels[channelIdx].filterResonance * 100.0f / FILTER_MAX_Q; },
            [&synth, channelIdx](int v) { synth.channels[channelIdx].filterResonance = FILTER_MAX_Q * (float)(v + 0.5f) / 100.0f; synth.channels[channelIdx].recalcFilter(); },
            0, 100, 1),
            
        MenuItem::Action("RESET",
            [&synth, channelIdx](TextGUI&) { synth.channels[channelIdx].reset(); })
    };
}

// Root Menu
std::vector<MenuItem> createRootMenu(Synth& synth, SynthState& state) {
    std::vector<MenuItem> menu;
    
    menu.push_back(MenuStructure::createLoadBankMenu(synth));

    // Channels submenu
    menu.push_back(MenuItem::Submenu("CHANNELS", [&synth]() {
        std::vector<MenuItem> items;
        for (uint8_t i = 0; i < 16; i++) {
            items.push_back(MenuItem::Submenu(
                String("CH ") + (i+1), 
                [&synth, i]() { return createChannelMenu(synth, i); }
            ));
        }
        return items;
    }));

    // Effects
    #ifdef ENABLE_REVERB
    menu.push_back(MenuItem::Submenu("REVERB", 
        [&state]() { return createReverbMenu(state); }));
    #endif
    
    #ifdef ENABLE_DELAY
    menu.push_back(MenuItem::Submenu("DELAY", 
        [&state]() { return createDelayMenu(state); }));
    #endif
    
    #ifdef ENABLE_CHORUS
    menu.push_back(MenuItem::Submenu("CHORUS", 
        [&state]() { return createChorusMenu(state); }));
    #endif

    // System
    menu.push_back(MenuItem::Submenu("SYSTEM", [&synth]() {
        return std::vector<MenuItem>{
            MenuItem::Value("FULL LOAD",
                [&synth]() { return synth.getSampleLoadMode() == SampleLoadMode::FULL_IF_FITS ? 1 : 0; },
                [&synth](int v) { synth.setSampleLoadMode(v ? SampleLoadMode::FULL_IF_FITS : SampleLoadMode::PRESET_ONLY); },
                0, 1, 1),
            MenuItem::Action("SAVE SETTINGS", [&synth](TextGUI& gui) {
                gui.beginBusy("SAVING SETUP...");
                synth.saveSynthState();
                gui.endBusy();
            }),
            MenuItem::Action("LOAD SETTINGS", [&synth](TextGUI& gui) {
                gui.beginBusy("LOADING SETUP...");
                synth.loadSynthState();
                gui.endBusy();
            }),
            MenuItem::Action("RESET ALL", [&synth](TextGUI&) {
                synth.GMReset();
            })
        };
    }));

    return menu;
}

} // namespace MenuStructure

#endif
