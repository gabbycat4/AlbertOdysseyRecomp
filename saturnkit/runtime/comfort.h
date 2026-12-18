// saturnkit runtime — the comfort menu (comfort.cpp): a panel over the held game. All of it on the window's thread.
#pragma once
#include <cstdint>

void comfort_start(double display_hz);           // the saved settings (or the usual ones) go to their switches
int  comfort_pictures();                         // pictures for each field of the game, 1 to 4, as set now
bool comfort_is_open();
void comfort_open();
void comfort_close();
void comfort_sync();                             // a switch was changed by its F-key: show what is true
bool comfort_nav(uint16_t pad, uint64_t ms);     // the pad as it is held (smpc.cpp's bits); true: a setting was changed
const uint32_t* comfort_note(uint64_t ms, int* w, int* h, uint32_t* version);   // a line for a while; nullptr: none
void comfort_quick_save();                       // F5: a state into the slot chosen in the menu
const uint32_t* comfort_panel(int* w, int* h, uint32_t* version);   // 0xAARRGGBB, opaque; version: goes up when redrawn
