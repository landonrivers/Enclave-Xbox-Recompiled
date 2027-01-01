#include "app/app.h"
#include "app/panel.h"
#include "game_names.h"
#include "windows_input.h"
#include "console.h"

// what the runtime asks of the game; strings must be set, hooks may stay null
// Keep the original executable names for the loader and saves.
const app::GameInfo app::kGame = {
    .title = L"Enclave Xbox Recompiled",        // window and splash
    .short_title = L"Enclave Xbox Recompiled",  // message boxes
    .name = L"" GAME_EXE,                 // window classes, crash dumps, handover event
    .log = GAME_EXE,                      // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Open Prepare.exe in the Enclave Xbox Recompiled folder first. Choose Default.xbe in your Xbox game folder.",
    .images = {{GAME_XBE, GAME_EXE}},     // each recompiled xbe and its exe, for title launches
    .options = {},                        // game settings kept in the settings file
    .load = xb03d::load,                      // reads more from the settings file's toml::table
    .save = xb03d::save,                      // writes more into it
    .init = xb03d::init,                      // after the settings load, before the window and boot
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = xb03::window,                    // the game window is up
    .message = xb03d::message,       // window messages first; true takes one
    .ui = xb03d::draw,               // ImGui drawing each frame, the settings panel on F10
    .pad = xb03d::pad,               // changes a polled pad
    .rumble = xb09::filter,                    // changes a rumble before it is set
    .font = nullptr,                      // reads a .ttf from the game's files for the F10 panel
    .picture_font = nullptr,              // or its letters as a picture
    .title_frame_rate = true,             // locked to the game's own rate; drop it once its speed is proven above
    .keyboard = true,                    // src feeds it the keyboard and mouse, INPUT DEVICES offers them
};
