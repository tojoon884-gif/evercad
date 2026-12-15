#pragma once

#include <string>

// Settings kept between runs, in a small "key=value" text file in platform::configDir().
struct Settings {
    std::string units = "m";    // UnitInfo::id
    std::string lastDir;        // last folder used in the file browser
    float uiScale = 1.0f;       // extra interface scale on top of the screen's own scaling
    int antialias = 4;
    std::string trayOpen = "Library|Paint Color";  // Qt window: the Default Tray's open panels, '|'-separated
    std::string trayKnown = "Library|Paint Color";  // ... panels the tray had when saved (newer panels start open)
    bool commandLogTools = false;  // Help > Command Log / Play Command Log shown (File > Settings)
    bool trayShown = true;                          // ... and whether the tray is shown at all          // multisampling of the 3D view: 0 (off), 2, 4 or 8 samples; read at start-up

    void load();
    bool save() const;
    static std::string filePath();
};
