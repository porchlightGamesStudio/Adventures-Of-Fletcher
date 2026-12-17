#include "save.h"
#include "sound.h"

#include "bn_algorithm.h"
#include "bn_music.h"
#include "bn_optional.h"
#include "bn_sound_handle.h"
#include "bn_vector.h"

#include "input.h"

namespace sound
{
    namespace
    {
        constexpr int FADE_OUT = 21;   // stopSong: 0.35 s
        constexpr int FADE_IN = 15;    // startSong: 0.25 s
        constexpr int BLIP_GAP = 4;    // textBlip: 55 ms
        constexpr int LINE_GAP = 24;   // lineSound: 0.4 s between the sounds of one line

        struct later
        {
            fx id;
            int frames;
            bn::fixed volume;
        };

        int wanted = NO_SONG;
        int playing = NO_SONG;
        int fade_out = 0;     // frames into fading the song out
        int fade_in = FADE_IN;
        int jingle_left = 0;
        int frame = 0;
        int last_blip = -100;
        bn::optional<bn::sound_handle> jingle_handle;
        bn::vector<later, 8> queue;

        bn::fixed song_volume(int id)
        {
            return bn::fixed(audio_info::SONG_VOLUME[id]) / 1024;
        }

        void play_now(fx id, bn::fixed volume)
        {
            if(save::opts().sound == 2)
            {
                return;
            }

            bn::fixed v = bn::min(bn::fixed(1), volume * audio_info::SFX_VOLUME[id] / 1024);
            audio_info::SFX_ITEMS[id].play(v);
        }

        void stop_song()
        {
            if(bn::music::playing())
            {
                bn::music::stop();
            }

            playing = NO_SONG;
            fade_out = 0;
        }

        // ------------------------------------------------------------ lineSound's patterns

        char low(char c)
        {
            return c >= 'A' && c <= 'Z' ? char(c + 32) : c;
        }

        bool word_char(char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        }

        bool boundary_before(const bn::string_view& t, int i)
        {
            return i == 0 || ! word_char(t[i - 1]);
        }

        bool boundary_at(const bn::string_view& t, int i)
        {
            return i >= t.size() || ! word_char(t[i]);
        }

        // case-insensitive: does t hold s at i?
        bool at(const bn::string_view& t, int i, const char* s)
        {
            for(; *s; ++s, ++i)
            {
                if(i >= t.size() || low(t[i]) != *s)
                {
                    return false;
                }
            }

            return true;
        }

        // (no strlen in this build: keep GCC from turning the loop into one)
        [[gnu::optimize("no-tree-loop-distribute-patterns")]] int length(const char* s)
        {
            int n = 0;

            while(s[n])
            {
                ++n;
            }

            return n;
        }

        // first i where t holds s, with a word boundary before it (\bs) and, if whole, after it too (\bs\b)
        int find(const bn::string_view& t, const char* s, bool whole)
        {
            int n = length(s);

            for(int i = 0; i + n <= t.size(); ++i)
            {
                if(boundary_before(t, i) && at(t, i, s) && (! whole || boundary_at(t, i + n)))
                {
                    return i;
                }
            }

            return -1;
        }

        // anywhere, any case
        int find_any(const bn::string_view& t, const char* s)
        {
            int n = length(s);

            for(int i = 0; i + n <= t.size(); ++i)
            {
                if(at(t, i, s))
                {
                    return i;
                }
            }

            return -1;
        }

        // \bkss+h+t?\b ("Kssht!", "Ksssshh")
        int find_static(const bn::string_view& t)
        {
            for(int i = 0; i < t.size(); ++i)
            {
                if(! boundary_before(t, i) || low(t[i]) != 'k')
                {
                    continue;
                }

                int j = i + 1, s = 0, h = 0;

                for(; j < t.size() && low(t[j]) == 's'; ++j, ++s) {}
                for(; j < t.size() && low(t[j]) == 'h'; ++j, ++h) {}

                if(j < t.size() && low(t[j]) == 't')
                {
                    ++j;
                }

                if(s >= 2 && h >= 1 && boundary_at(t, j))
                {
                    return i;
                }
            }

            return -1;
        }

        // \bhoo+(-hoo)?\b or \bwhooo
        int find_hoot(const bn::string_view& t)
        {
            for(int i = 0; i < t.size(); ++i)
            {
                if(boundary_before(t, i) && at(t, i, "hoo"))
                {
                    int j = i + 3;

                    for(; j < t.size() && low(t[j]) == 'o'; ++j) {}

                    if(boundary_at(t, j))
                    {
                        return i;
                    }
                }
            }

            return find(t, "whooo", false);
        }

        bool starts(const bn::string_view& t, const char* s)
        {
            int i = 0;

            for(; *s; ++s, ++i)
            {
                if(i >= t.size() || t[i] != *s)
                {
                    return false;
                }
            }

            return boundary_at(t, i);
        }

        int find_item(const bn::string_view& t)
        {
            return starts(t, "Fletcher found") || starts(t, "Fletcher got") || starts(t, "Fletcher picked up") ||
                    starts(t, "He got") || starts(t, "You got") ? 0 : -1;
        }

        int find_heal(const bn::string_view& t)
        {
            int best = -1;

            for(const char* s : { "all better", "patched up your critters", "feel great", "everyone's healed" })
            {
                int i = find_any(t, s);

                if(i >= 0 && (best < 0 || i < best))
                {
                    best = i;
                }
            }

            return best;
        }

        int min_found(int a, int b)
        {
            return a < 0 ? b : b < 0 ? a : bn::min(a, b);
        }
    }

    void want(int song_id)
    {
        wanted = song_id;
    }

    int zone_song(int zone)
    {
        return zone >= 1 && zone <= 8 ? audio_info::SONG_Z1 + zone - 1 : audio_info::SONG_Z1;
    }

    void jingle(jingle_id id)
    {
        stop_song();

        if(jingle_handle && jingle_handle->active())
        {
            jingle_handle->stop();
        }

        if(save::opts().sound != 0)
        {
            return;   // (the jingles are music)
        }

        bn::fixed v = bn::min(bn::fixed(1), bn::fixed(audio_info::JINGLE_VOLUME[id]) / 1024);
        jingle_handle = audio_info::JINGLE_ITEMS[id].play(v);
        jingle_left = audio_info::JINGLE_FRAMES[id];
    }

    void tune(fx id)
    {
        stop_song();

        if(jingle_handle && jingle_handle->active())
        {
            jingle_handle->stop();
        }

        if(save::opts().sound == 2)
        {
            return;
        }

        bn::fixed v = bn::min(bn::fixed(1), bn::fixed(audio_info::SFX_VOLUME[id]) / 1024);
        jingle_handle = audio_info::SFX_ITEMS[id].play(v);
        jingle_left = audio_info::SFX_FRAMES[id];
    }

    void stop_tune()
    {
        if(jingle_handle && jingle_handle->active())
        {
            jingle_handle->stop();
        }

        if(jingle_left > 1)
        {
            jingle_left = 1;
        }
    }

    bool tune_playing()
    {
        return jingle_left > 0;
    }

    void play(fx id, int delay, bn::fixed volume)
    {
        if(delay <= 0)
        {
            play_now(id, volume);
        }
        else if(! queue.full())
        {
            queue.push_back(later{ id, delay, volume });
        }
    }

    void text_blip()
    {
        if(frame - last_blip >= BLIP_GAP)
        {
            last_blip = frame;
            play_now(audio_info::SFX_BLIP, 1);
        }
    }

    void line_sounds(const bn::string_view& t)
    {
        struct hit
        {
            int at;
            fx id;
        };

        hit found[] = {
            { find(t, "thunk", true), audio_info::SFX_THUNK },
            { find_static(t), audio_info::SFX_STATIC },
            { find_hoot(t), audio_info::SFX_HOOT },
            { find(t, "beep", true), audio_info::SFX_BEEP },
            { find(t, "fwee", false), audio_info::SFX_WHISTLE },
            { find(t, "clank", true), audio_info::SFX_CLANK },
            { find(t, "bang!", false), audio_info::SFX_BANG },
            { find(t, "whirr", false), audio_info::SFX_WHIRR },
            { min_found(find(t, "tweet", true), find(t, "chirp", true)), audio_info::SFX_TWEET },
            { find(t, "splash", true), audio_info::SFX_SPLASH },
            { find(t, "ding", true), audio_info::SFX_BELL },
            { min_found(find(t, "zap!", false), find(t, "bzzt", true)), audio_info::SFX_ZAP },
            { find_item(t), audio_info::SFX_ITEM },
            { find_heal(t), audio_info::SFX_HEAL },
        };

        constexpr int COUNT = sizeof(found) / sizeof(found[0]);

        // up to three, in the order the words come (a stable sort, like the web game's)
        hit hits[COUNT];
        int n = 0;

        for(const hit& h : found)
        {
            if(h.at >= 0)
            {
                int j = n++;

                for(; j > 0 && hits[j - 1].at > h.at; --j)
                {
                    hits[j] = hits[j - 1];
                }

                hits[j] = h;
            }
        }

        for(int i = 0; i < n && i < 3; ++i)
        {
            play(hits[i].id, i * LINE_GAP);
        }
    }

    void menu_keys()
    {
        if(input::up_pressed() || input::down_pressed() || input::left_pressed() || input::right_pressed())
        {
            play(audio_info::SFX_MOVE);
        }
        else if(input::a_pressed())
        {
            play(audio_info::SFX_SELECT);
        }
        else if(input::b_pressed() || input::start_pressed())
        {
            play(audio_info::SFX_BACK);
        }
    }

    void update()
    {
        ++frame;

        for(int i = 0; i < queue.size();)
        {
            if(--queue[i].frames <= 0)
            {
                play_now(queue[i].id, queue[i].volume);
                queue.erase(queue.begin() + i);
            }
            else
            {
                ++i;
            }
        }

        if(jingle_left > 0)
        {
            if(--jingle_left > 0)
            {
                return;
            }

            jingle_handle.reset();
        }

        int target = save::opts().sound != 0 ? int(NO_SONG) : wanted;   // (No Music, or Off)

        if(target != playing)
        {
            if(playing != NO_SONG && bn::music::playing())
            {
                ++fade_out;

                if(fade_out >= FADE_OUT)
                {
                    stop_song();
                }
                else
                {
                    bn::music::set_volume(song_volume(playing) * (FADE_OUT - fade_out) / FADE_OUT);
                }
            }
            else
            {
                stop_song();

                if(target != NO_SONG)
                {
                    audio_info::SONG_ITEMS[target].play(song_volume(target) / FADE_IN, true);
                    playing = target;
                    fade_in = 1;
                }
            }
        }
        else if(playing != NO_SONG)
        {
            if(fade_out)
            {
                // wanted again while fading out: come back up from where it was
                fade_in = bn::max(1, FADE_IN * (FADE_OUT - fade_out) / FADE_OUT);
                fade_out = 0;
            }

            if(fade_in < FADE_IN)
            {
                ++fade_in;
                bn::music::set_volume(song_volume(playing) * fade_in / FADE_IN);
            }
        }
    }
}
