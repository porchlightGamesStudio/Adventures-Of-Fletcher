#pragma once

// The web game's sound (audio.js): its songs, jingles and effects, rendered offline from audio.js itself
// (tools/audio_render, tools/export_audio.py) and played back with Butano's Maxmod.
//
// What plays is decided like musicForPlace(): each loop says which song fits where Fletcher is (want()), and the
// music fades over to it. A jingle pauses the music and then picks it back up from the top.

#include "bn_fixed.h"
#include "bn_string_view.h"

#include "audio_info.h"

namespace sound
{
    using song = audio_info::song_id;
    using jingle_id = audio_info::jingle_id;
    using fx = audio_info::sfx_id;

    constexpr int NO_SONG = -1;

    // The song that fits right now (NO_SONG for silence).
    void want(int song_id);

    // The song for a zone number (1-8; anything else plays zone 1's).
    [[nodiscard]] int zone_song(int zone);

    // A short tune over a pause in the music (the music comes back from the top when it ends).
    void jingle(jingle_id id);

    // A long effect played like a jingle, over a pause in the music (Ray's song); stop_tune() cuts it off.
    void tune(fx id);
    void stop_tune();
    [[nodiscard]] bool tune_playing();

    // An effect, after delay frames, at volume (1 = the web game's level).
    void play(fx id, int delay = 0, bn::fixed volume = 1);

    // The dialog tick: one soft blip every few letters (at most one every 55 ms).
    void text_blip();

    // Sounds heard in a story line ("Thunk!", "Kssht!", "Hoo-hoo!"...): up to three, in the order the words come.
    void line_sounds(const bn::string_view& text);

    // Menu keys (menu.js menuInput): move on a direction, select on A, back on B or START.
    void menu_keys();

    // Call once a frame, before bn::core::update().
    void update();
}
