#pragma once

// Three save slots in SRAM (the web game's localStorage slots, Version 108). A save is the whole game_state
// plus where Fletcher stands, like writeSave({ scene, roomKey, x, y, facing, ...GAME }).

#include <cstdint>

namespace save
{
    constexpr int SLOTS = 3;

    struct place
    {
        int room = -1;      // room_info index, or -1 outdoors
        int x = 0, y = 0;
        int facing = 0;
        int door_x = -1, door_y = -1;   // in a room: its door outside (data.door)
    };

    // what the title shows for a slot
    struct summary
    {
        bool used = false;
        int lead_species = -1;
        int lead_art = 0;
        int badges = 0;
        int caught = 0;
        int day = 1;
        uint32_t play_frames = 0;
    };

    // OPTIONS (engine.js OPTION_DEFS), kept for the whole cartridge like the web game's localStorage, not per slot
    struct options
    {
        int text = 1;       // Text Speed: Slow, Normal, Fast, Instant
        int run = 0;        // Running: Hold B, Always Run
        int follow = 1;     // Partner Follows: Off, On
        int sound = 0;      // Sound: On, No Music, Off
    };

    [[nodiscard]] options& opts();
    void write_options();

    void init();                            // reads the header (a blank cartridge gets a fresh one)
    [[nodiscard]] int current();            // the slot being played (0-2): SAVE_SLOT
    void use(int slot);                     // switch slots (remembered, like SLOT_KEY)
    [[nodiscard]] summary peek(int slot);
    bool load(int slot, place& where);      // fills `game`; false if the slot is empty
    void write(const place& where);         // the current slot
    void erase(int slot);
}
