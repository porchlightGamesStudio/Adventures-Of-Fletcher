#include <new>
#include "story.h"
#include "faces.h"

#include "bn_random.h"
#include "bn_common.h"
#include "bn_algorithm.h"
#include "dialog.h"
#include "people.h"
#include "encounters.h"

#define EWRAM_BSS __attribute__((section(".sbss")))

BN_DATA_EWRAM_BSS game_state game;   // out of IWRAM, which the stack needs

namespace
{
    constexpr int POOL = 64;
    EWRAM_BSS bn::string<320> pool[POOL];   // room for a goal line with words around it

    bn::random rng;

    // mons.js: the three starters
    struct starter
    {
        const char* name;
        const char* type;
        const char* blurb;
        const char* greeting;    // engine.js PET_GREETING
        const char* home_line;   // engine.js PET_HOME_LINES
        const char* partner[4];  // story.js PARTNER_LINES
    };

    constexpr starter STARTERS[3] = {
        { "Pepper", "Water",
          "A gray and black Lab mix who has never met a puddle he didn't jump in. Loyal, fast, and always ready to fetch.",
          "He thumps his tail and drops a soggy tennis ball at your feet.",
          "Pepper wags his tail so hard his whole body wiggles.",
          { "Pepper looks up at you, tail wagging like crazy!", "Pepper sniffs the ground. Something smells interesting!",
            "Pepper nudges your hand. Belly rub time?", "Pepper found a stick! He looks very proud of himself." } },
        { "Flint", "Fire",
          "A big, round orange tabby. She moves slowly, but nothing knocks her over. Her tail glows like a warm fireplace.",
          "She blinks slowly and stretches by the warm stove.",
          "Flint is curled up by the stove, glowing warm.",
          { "Flint purrs. Her tail flame flickers warm and cozy.", "Flint lets out a big, lazy yawn.",
            "Flint rubs against your leg. She's hinting about snacks.", "Flint flops over in a sunny spot." } },
        { "Cinder", "Grass",
          "A gray and white cat who guards the backyard forest. He wears his ranger hat everywhere and takes fire safety very seriously.",
          "He tips his ranger hat and stops watching the fish.",
          "Cinder is back to watching the fish tank.",
          { "Cinder tips his ranger hat at you.", "Cinder keeps a careful eye on the trees.",
            "Cinder checks for campfires. All clear!", "Cinder's tail twitches. He's on patrol." } },
    };

    // story.js COUNTER: Delaney picks the one that beats yours
    constexpr int COUNTER[3] = { CINDER, PEPPER, FLINT };

    void give_nets(script& s)
    {
        s.say({ "Here, take these. They're CRITTER NETS." });
        game.bag[mon_data::IT_NET] += 5;
        game.nets = true;
        s.say({ "Fletcher got 5 CRITTER NETS!" });
        s.say({ "Once you've battled a wild critter a bit, toss a net to catch it." });
    }

    // the story starts: Dad's critter whistle is missing, and Jonas says something is spooking the bunnies
    void zone1_kickoff(script& s)
    {
        s.say({ "Oh, and have you seen my CRITTER CALL whistle?",
                "It's a little silver whistle I built in the shop. Critters can hear it from far away.",
                "I can't find it anywhere! Tell me if you see it." });
        s.say({ "Also, Jonas's mom called. The bunnies by the pond end of Fawn Dr are going crazy.",
                "Jonas says something is spooking them. Go check it out!" });
        game.z1_start = true;
    }
}

void new_game()
{
    game.~game_state();
    new(&game) game_state();   // in place: no 1.2 KB temporary on the stack
    game.bag[mon_data::IT_POTION] = 3;      // NEW_GAME's bag
    game.bag[mon_data::IT_HOUSE_KEY] = 1;
    game.trainer_id = 10000 + roll(90000);
}

namespace
{
    constexpr int GUIDE_SIZE = 33;   // mons.js GUIDE_SIZE: Libertalon (No. 34) shows up once it has been seen

    int species_numbered(int no)
    {
        for(int sp = 0; sp < mon_data::MONS; ++sp)
        {
            if(mon_data::MON_LIST[sp].no == no)
            {
                return sp;
            }
        }

        return -1;
    }
}

int guide_size()
{
    int last = GUIDE_SIZE;

    for(int sp = 0; sp < mon_data::MONS; ++sp)
    {
        if(mon_data::MON_LIST[sp].no > GUIDE_SIZE && (game.seen >> sp) & 1)
        {
            last = mon_data::MON_LIST[sp].no;
        }
    }

    int count = 0;

    for(int no = 1; no <= last; ++no)
    {
        int sp = species_numbered(no);
        count += sp >= 0 && mon_data::MON_LIST[sp].phases ? mon_data::MON_LIST[sp].phases : 1;
    }

    return count;
}

bool guide_entry(int index, int& species, int& phase)
{
    for(int no = 1; no <= mon_data::MONS; ++no)
    {
        int sp = species_numbered(no);
        int forms = sp >= 0 && mon_data::MON_LIST[sp].phases ? mon_data::MON_LIST[sp].phases : 1;

        if(index < forms)
        {
            species = sp;
            phase = index;
            return sp >= 0;
        }

        index -= forms;
    }

    return false;
}

int guide_index(int species, int phase)
{
    int index = 0;

    for(int no = 1; no <= mon_data::MONS; ++no)
    {
        int sp = species_numbered(no);
        int forms = sp >= 0 && mon_data::MON_LIST[sp].phases ? mon_data::MON_LIST[sp].phases : 1;

        if(sp == species)
        {
            return index + (forms > 1 ? bn::min(phase, forms - 1) : 0);
        }

        index += forms;
    }

    return 0;
}

bool guide_seen(int index)
{
    return (game.seen_ph >> index) & 1;
}

bool guide_caught(int index)
{
    return (game.caught_ph >> index) & 1;
}

void mark_seen(int species, int phase)
{
    game.seen |= uint64_t(1) << species;
    game.seen_ph |= uint64_t(1) << guide_index(species, phase);
}

void mark_caught(int species, int phase)
{
    mark_seen(species, phase);
    game.caught |= uint64_t(1) << species;
    game.caught_ph |= uint64_t(1) << guide_index(species, phase);
}

const char* species_name(int species)
{
    return species >= 0 && species < 3 ? STARTERS[species].name : "";
}

// ---------------------------------------------------------------- script

void script::clear()
{
    _steps.clear();
    _next = 0;
    _used = 0;
    _waiting = false;
    _speaker = -1;
    _speaker_first = false;
    _card = -1;
}

void script::card(int species, int phase)
{
    if(_next >= _steps.size() && ! _speaker_first)
    {
        clear();
        _speaker_first = true;
    }

    _card = species;
    _card_phase = phase;
}

void script::speaker(int who)
{
    if(_next >= _steps.size() && ! _speaker_first)
    {
        clear();
        _speaker_first = true;
    }

    _speaker = who;
}

void script::say(std::initializer_list<bn::string_view> lines, bool ask)
{
    if(_next >= _steps.size() && ! _speaker_first)
    {
        clear();   // everything queued so far has run: start over (unless speaker() just did, for this)
    }

    _speaker_first = false;

    step st { ACT_NONE, 0, _used, 0, ask, _speaker, _card, _card_phase };
    _card = -1;

    for(const bn::string_view& line : lines)
    {
        if(_used < POOL)
        {
            pool[_used++] = bn::string<320>(line.substr(0, bn::min(line.size(), 320)));
            ++st.count;
        }
    }

    if(! _steps.full())
    {
        _steps.push_back(st);
    }
}

void script::act(int action, int arg)
{
    if(_next >= _steps.size() && ! _speaker_first)
    {
        clear();
    }

    _speaker_first = false;

    if(! _steps.full())
    {
        _steps.push_back(step { action, arg, 0, 0, false });
    }
}

int script::run(dialog& talk, int& arg)
{
    if(_waiting || _next >= _steps.size())
    {
        return ACT_NONE;
    }

    const step& st = _steps[_next++];

    if(st.action == ACT_NONE)
    {
        bn::string_view views[8];
        int n = st.count < 8 ? st.count : 8;

        for(int i = 0; i < n; ++i)
        {
            views[i] = pool[st.first + i];
        }

        talk.set_speaker(st.speaker);

        if(st.card >= 0)
        {
            talk.set_card(st.card, st.card_phase);
        }

        talk.say_views(views, n, st.ask);
        return ACT_NONE;
    }

    if(st.action == ACT_DELANEY_LEAVES)
    {
        _waiting = true;
    }

    arg = st.arg;
    return st.action;
}

// ---------------------------------------------------------------- the family

void dad_talk(script& s)
{
    s.speaker(faces::DAD);
    s.act(ACT_FACE_PLAYER, 1);

    if(! game.dad_intro)
    {
        s.say({ "Morning, buddy! Have you looked outside today?",
                "There are wild critters all over the neighborhood! Cottontails, squirrels, box turtles..." });
        s.say({ "They've all been acting a little... different. Nobody knows why." });
        s.say({ "People who study critters and team up with them are called CRITTER TRAINERS.",
                "I want you to explore the neighborhood and record every critter you find in your FIELD GUIDE." });
        s.say({ "But it's not safe to go alone. Pepper, Flint, and Cinder all want to come with you!",
                "Pepper is a WATER type. Flint is a FIRE type. Cinder is a GRASS type.",
                "Water beats Fire, Fire beats Grass, and Grass beats Water. Remember that!",
                "Go on, pick your partner! Talk to whichever pet you want to bring." });
        game.dad_intro = true;
        return;
    }

    if(game.partner < 0)
    {
        s.say({ "Go on, pick your partner! Pepper's by his bed, Flint's by the stove, and Cinder's watching the fish." });
        return;
    }

    if(! game.nets)
    {
        give_nets(s);
        zone1_kickoff(s);
        s.say({ "One more thing. Your mom has something for you in the kitchen." });
        return;
    }

    if(game.bag[mon_data::IT_GUITAR_PICK])
    {
        // found his lucky pick out in the park
        game.bag[mon_data::IT_GUITAR_PICK] = 0;
        game.bag[mon_data::IT_SUPER_POTION] += 3;
        game.pick_returned = true;
        s.say({ "Is that... my LUCKY PICK? I've been looking everywhere for this!",
                "Where'd you find it? The park? I must have dropped it on a walk.",
                "Thanks, buddy. Here, take these. You've earned them.", "Fletcher got 3 SUPER POTIONS!" });
        return;
    }

    if(! game.z1_start)
    {
        zone1_kickoff(s);
        return;
    }

    s.say({ dad_tip() });
}

int wild_seen()
{
    // every critter but the three pets and Libertalon (mons.js wild: true)
    uint64_t wild = ((uint64_t(1) << 33) - 1) & ~uint64_t(7);
    return __builtin_popcountll(game.seen & wild);
}

const char* dad_tip()
{
    constexpr const char* TIPS[] = {
        "Remember the triangle: Water beats Fire, Fire beats Grass, and Grass beats Water.",
        "Press START and open the MAP if you ever get lost. Home has the yellow marker.",
        "Hold B to run. Or turn on Always Run in OPTIONS.",
        "If your partner gets hurt, use a POTION from your BAG, or come home and Mom will help.",
        "Every new critter you see goes in your FIELD GUIDE. See if you can fill it up!",
        "Mossback is slow but super tough. Cottonhop is fast but runs out of steam quick.",
        "Birdmore is based on the Baltimore oriole, a bright orange songbird!",
        "Battle a wild critter until its HP is low, then throw a CRITTER NET. The lower the HP, the better your chances!",
        "Your critters get stronger every time they win. Keep battling and they'll learn new moves!",
        "Save your game from the menu now and then. Better safe than sorry!",
        "Some critters only come out at night. But only go looking if your mom says it's okay!",
        "Got more than six critters? The extras rest in the CRITTER BOX I set up on your computer. Swap them anytime!",
        "Need supplies? The CRITTER MART on your computer delivers. Just don't spend all your money in one place!",
    };
    constexpr int COUNT = int(sizeof(TIPS) / sizeof(TIPS[0]));

    if(! wild_seen())
    {
        return "Try walking through the tall grass. That's where wild critters hide!";
    }

    if(is_night())
    {
        return "It's dark, buddy. Listen to your mom and head home. ...Fun fact: Glowbugs love the night.";
    }

    if(game.tip % 2 == 0 && game.z1_start)
    {
        ++game.tip;   // every other tip: what to do next
        return zone_goal();
    }

    int i = game.tip % COUNT;
    game.tip = i + 1;
    return TIPS[i];
}

// ---------------------------------------------------------------- Delaney the rival (story.js)

namespace
{
    // her partner grows into an Adult at Lv 24, in rival battle 4 at the soccer field: until then her training
    // stops at Lv 23 (rivalCap: GAME.flags.del4 ? 99 : 23)
    int rival_cap()
    {
        return game.del4 ? 99 : 23;
    }

    const char* rival_name()
    {
        return game.rival >= 0 ? species_name(game.rival) : "my partner";
    }
}

void rival_up(int level)
{
    game.rival_level = bn::max(game.rival_level, bn::min(level, rival_cap()));
}

void rival_train()
{
    if(game.rival < 0 || game.party.empty())
    {
        return;
    }

    int top = 0;

    for(const critter& m : game.party)
    {
        top = bn::max(top, int(m.level));
    }

    if(game.rival_level < top - 1)
    {
        rival_up(bn::min(top - 1, game.rival_level + 1 + roll(2)));
    }
}

void rival_battle_over(bool won, int level)
{
    game.del_waiting = false;
    ++game.del_battles;

    if(won)
    {
        ++game.del_wins;
        game.del_last = 1;
        rival_up(level + 2);   // losing makes her train extra hard
    }
    else
    {
        ++game.del_losses;
        game.del_last = 2;
        game.del_gloat = true;   // she runs home and tells Mom
        rival_up(level + 1);
    }

    game.del_after_at = game.day * 1440 + game.clock + 20;   // and she calls about it a little later
}

const char* const EAGLE_BOSSES[EAGLE_BOSS_COUNT] = { "jonas", "desmond", "bobby", "greta", "elodie", "remy", "conrad", "thornton" };

int eagle_boss(const char* id)
{
    for(int i = 0; i < EAGLE_BOSS_COUNT; ++i)
    {
        if(bn::string_view(id) == EAGLE_BOSSES[i])
        {
            return i;
        }
    }

    return -1;
}

bool eagle_ready()
{
    return game.game_done && game.eagle_clues == (1 << EAGLE_BOSS_COUNT) - 1;
}

bool eagle_caught()
{
    return game.caught & (uint64_t(1) << mon_data::SP_LIBERTALON);
}

bool eagle_here()
{
    return eagle_ready() && ! eagle_caught() && game.eagle_gone != game.day && game.clock >= 6 * 60 && game.clock < 12 * 60;
}

void del_brag(bn::istring& out)
{
    out.clear();
    int last = game.del_last;

    if(last && ! game.del_waiting && roll(100) < 45)
    {
        if(last == 2)
        {
            // she won the last battle: rub it in (DEL_GLOAT)
            switch(roll(5))
            {
            case 0:
                out.append("What's the score again? Oh right. Delaney ");
                out.append(bn::to_string<8>(game.del_losses));
                out.append(", Fletcher ");
                out.append(bn::to_string<8>(game.del_wins));
                out.append(". Just checking!");
                return;
            case 1: out.append("I'm still the champion of this house. Bow down! ...Kidding. Kind of."); return;
            case 2: out.append(rival_name()); out.append(" keeps asking when we get to beat you again."); return;
            case 3: out.append("I drew a picture of me winning our battle. Mom put it on the fridge!"); return;
            default: out.append("Remember our battle? I do. Every. Single. Day."); return;
            }
        }

        // he won the last battle: she'll try harder next time (DEL_VOW)
        switch(roll(5))
        {
        case 0: out.append("Don't get a big head. Next time, I'm gonna WIN."); return;
        case 1: out.append(rival_name()); out.append(" and I practice every single day now. You'd better watch out!"); return;
        case 2: out.append("I've been studying the type triangle. Water, Fire, Grass... I KNOW things now."); return;
        case 3: out.append("That battle was a fluke. A big, lucky fluke."); return;
        default: out.append("One of these days I'm gonna beat you. You'll see!"); return;
        }
    }

    // DEL_LINES
    switch(roll(14))
    {
    case 0:
        out.append("I've seen ");
        out.append(bn::to_string<8>(wild_seen() + 2));
        out.append(" critters already. How many have YOU seen? Ha!");
        return;
    case 1: out.append(rival_name()); out.append(" just learned a new trick. You're gonna be SO jealous."); return;
    case 2: out.append(rival_name()); out.append(" likes me better than you. It's true. I asked."); return;
    case 3: out.append("I ate the last popsicle. Sorry! ...Not sorry!"); return;
    case 4:
        out.append(game.del_waiting ? "Battle me! I'm in front of our house. Unless you're too scared!"
                                    : "Someday we're gonna battle again, and I'm gonna WIN.");
        return;
    case 5: out.append("Mom said I can stay up later than you. Just kidding. ...Or am I?"); return;
    case 6: out.append("I'm by the big oak tree. No wait, the OTHER big oak tree. Never mind!"); return;
    case 7: out.append("Stop calling me! I'm busy being awesome."); return;
    case 8: out.append("Bet you can't find a Glowbug. I found like a hundred. Okay, one. But still!"); return;
    case 9:
        if(game.rival >= 0 && roll(2) == 0 && game.rival_level < (game.party.empty() ? 5 : game.party[0].level) + 1)
        {
            rival_up(game.rival_level + 1);
        }

        out.append(rival_name());
        out.append(" is level ");
        out.append(bn::to_string<8>(game.rival_level));
        out.append(" now! What level is yours? Ha!");
        return;
    case 10: out.append("I told Mom you didn't make your bed. You're welcome!"); return;
    case 11:
        out.append(game.zone >= 5 ? "I went to the new playground FIRST. The slide is SO fast. Ha!" : "I can swing higher than you. It's true!");
        return;
    case 12:
        out.append(game.zone >= 6 ? "I scored a goal at the soccer field! Well, almost. A mole stole the ball."
                                  : "Bet I can run faster than you. Wanna race? ...Later.");
        return;
    default:
        out.append(game.zone >= 8 ? "I saw a SUPER shiny red car on the cul-de-sac. I'm getting one when I'm big. A purple one."
                                  : "Mom says I can't have a car until I'm sixteen. No fair!");
        return;
    }
}

void rival_grow_lines(bn::istring& first, bn::istring& second, bn::istring& third)
{
    int ph = phase_for(game.rival, game.rival_level);
    int label = mon_data::MON_LIST[game.rival].phase_label[ph];
    const char* upper = label == 0 ? "YOUNG" : label == 1 ? "TEEN" : "ADULT";
    first = "Fletcher! GUESS WHAT! ";
    first.append(rival_name());
    first.append(" just grew into ");
    first.append(label == 2 ? "an " : "a ");
    first.append(upper);
    first.push_back('!');
    second = rival_name();
    second.append(" is level ");
    second.append(bn::to_string<8>(game.rival_level));
    second.append(" now. Isn't that SO cool?");

    if(! game.del_challenge)
    {
        third = "Bet yours can't do THAT. Ha!";
    }
    else if(game.del_waiting && ! game.del_battles)
    {
        third = "And I'm STILL waiting in front of our house, slow-mo!";
    }
    else if(game.del_last == 2)
    {
        third = "Wanna lose to me AGAIN? Come battle me. I'm waiting in front of our house!";
    }
    else
    {
        third = "Now we're WAY stronger than you. I want a rematch! I'm waiting in front of our house!";
    }
}

void mom_talk(script& s)
{
    s.speaker(faces::MOM);
    s.act(ACT_FACE_PLAYER, 0);

    if(game.partner < 0)
    {
        s.say({ "Morning, sweetie! Your dad wants to show you something. He's in the living room." });
        return;
    }

    if(! game.watch)
    {
        s.say({ "Before you go, your dad and I got you something.", "Your very own SMARTWATCH!" });
        game.smartwatch = true;
        game.bag[mon_data::IT_SMARTWATCH] = 1;
        game.watch = true;
        s.say({ "Fletcher got a SMARTWATCH!" });
        s.say({ "Now we can call you, and you can call us. Open WATCH from the menu.",
                "Delaney has one too, so... good luck with that.",
                "And promise me you'll come home when it starts getting dark. It's not safe out there at night!" });
        return;
    }

    // she patches up the team every time (momTalk: healTeam)
    bool hurt = false;

    for(critter& m : game.party)
    {
        hurt |= heal_critter(m);
    }

    // Zone 8: Mom's pantry clue, then (once Delaney has called) she wonders where Delaney went
    if(game.zone >= 8 && ! game.game_done)
    {
        if(! game.mom_treats)
        {
            game.mom_treats = true;
            s.say({ "Fletcher, have you been eating the Critter Treats again?", "This bag was full on Monday. Now it's almost empty!",
                    "Who keeps eating these? They're not even for people!" });
            s.speaker(faces::FLETCHER);
            s.say({ "...I know who." });
            return;
        }

        if(game.finale == 1 && ! game.mom_sister)
        {
            game.mom_sister = true;
            s.say({ "Have you seen your sister? She was just here...",
                    "She took her teddy bear and went out the back door. Is everything okay?" });
            return;
        }
    }

    if(game.game_done && ! game.mom_thanks)
    {
        game.mom_thanks = true;
        s.say({ "Good morning, my hero! Delaney is out in the front yard. She's been smiling all morning.",
                "Thank you for being so kind to her, sweetie." });
        return;
    }

    if(is_night())
    {
        s.say({ "It's late, honey! Let me tuck your team in...", "There. Now go upstairs and get some sleep." });
        return;
    }

    if(hurt)
    {
        bn::string<64> better("There we go. ");
        better.append(game.party.empty() ? "your partner" : species_name(game.party[0].species));
        better.append(" is all better!");
        s.say({ "You look tired! Let me patch up your team.", better });
        return;
    }

    constexpr const char* LINES[] = {
        "Did you remember to brush your teeth?", "Be home before dark, okay? Love you!",
        "If your team gets tired, come see me and I'll fix them right up.", "Want a snack before you go back out?"
    };
    s.say({ LINES[rng.get_int(4)] });
}

void delaney_talk(script& s)
{
    s.speaker(faces::DELANEY);
    s.act(ACT_FACE_PLAYER, 2);

    if(! game.dad_intro)
    {
        s.say({ "Dad says he has a surprise. I bet it's for ME." });
    }
    else
    {
        s.say({ "Hurry up and pick already! ...Not that I care or anything." });
    }
}

void pet_talk(script& s, int species)
{
    const starter& m = STARTERS[species];

    if(! game.dad_intro)
    {
        bn::string<96> line(m.name);
        line.append(" looks over at Dad. Maybe talk to Dad first.");
        s.say({ line });
        return;
    }

    if(game.partner >= 0)
    {
        bn::string<120> line(m.name);
        line.append(" will guard the house while you and ");
        line.append(STARTERS[game.partner].name);
        line.append(" explore.");
        s.card(species);
        s.say({ m.home_line, line });
        return;
    }

    bn::string<120> hello("It's ");
    hello.append(m.name);
    hello.append("! ");
    hello.append(m.greeting);
    bn::string<64> type(m.name);
    type.append(" is a ");
    type.append(m.type);
    type.append(" type.");
    bn::string<64> take("Take ");
    take.append(m.name);
    take.append(" on your adventure?");
    s.card(species);
    s.say({ hello, m.blurb, type, take }, true);
    s.act(ACT_PICK_PET, species);
}

void rival_picks(script& s, int mine)
{
    int r = COUNTER[mine];
    const starter& rd = STARTERS[r];
    const starter& md = STARTERS[mine];

    s.say({ "Hey! No fair! If Fletcher gets a partner, I want one too!" });
    s.say({ "Ha! Okay, okay. Delaney, you can pick one too." });
    bn::string<64> pick("I pick ");
    for(const char* c = rd.name; *c; ++c)
    {
        pick.push_back(*c >= 'a' && *c <= 'z' ? char(*c - 32) : *c);
    }
    pick.push_back('!');
    bn::string<120> why(rd.name);
    why.append(" is a ");
    why.append(rd.type);
    why.append(" type, and ");
    why.append(rd.type);
    why.append(" beats ");
    why.append(md.type);
    why.append(". So I win. Ha!");
    s.say({ pick, why });
    s.act(ACT_RIVAL_PICKS, r);
    bn::string<64> joined(rd.name);
    joined.append(" joined Delaney's team!");
    s.card(r);
    s.say({ joined });
    s.say({ "Fletcher! I'm gonna find WAY more critters than you.", "See ya later, slow-mo!" });
    s.act(ACT_DELANEY_LEAVES);
    s.say({ "That sister of yours..." });
    give_nets(s);
    zone1_kickoff(s);
    s.say({ "One more thing. Your mom has something for you in the kitchen." });
}

// followerTalk: one of its lines (tired when the lead is low, or a night line half the time after dark), with the
// lead's card
void partner_talk(script& s)
{
    constexpr const char* NIGHT[3] = { "Pepper stays extra close to you in the dark.",
                                       "Flint's tail glows like a little night-light.",
                                       "Cinder's eyes shine in the dark. Nothing gets past him." };
    const starter& d = STARTERS[game.partner];
    bn::string<120> line(d.partner[rng.get_int(4)]);

    if(! game.party.empty() && game.party[0].hp * 3 <= max_hp(game.party[0]))
    {
        line = d.name;
        line.append(" looks tired. Mom can fix that up.");
    }
    else if(is_night() && rng.get_int(2) == 0)
    {
        line = NIGHT[game.partner];
    }

    if(! game.party.empty())
    {
        s.card(game.party[0].species, game.party[0].phase);
    }

    s.say({ line });
}

bool home_mat_stop(script& s)
{
    if(game.partner < 0)
    {
        s.say({ game.dad_intro ? "Wait! It's not safe to explore alone. Pick a partner first!" : "Wait! Dad wants to talk to you first." });
        return true;
    }

    if(! game.watch)
    {
        s.say({ "Wait, Fletcher! Come here before you go!" });
        return true;
    }

    return false;
}

int badge_count()
{
    return __builtin_popcount(unsigned(game.badges));
}

// zones.js ZONE_REPORTS (Zone 1 so far): Dad hears about the boss, fixes a bike, and the next zone opens
void zone_report(script& s)
{
    s.act(ACT_FACE_PLAYER, 1);   // Dad (family id 1) turns to Fletcher: just home, he stands below him
    s.speaker(faces::DAD);
    int zone = game.report;
    game.report = 0;

    if(zone == 2)
    {
        bool ribbon = game.clues & 2;   // trainer_data::CLUES[1]: the bow ribbon
        s.say({ "You beat Desmond AND got the SIGNAL BADGE? That's my buddy!", "Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(ribbon)
        {
            s.say({ "A bow ribbon, tied on a fence? Next to more Critter Treats?", "First a popsicle stick, now a bow.",
                    "So the treat dropper might be a girl. A girl who likes popsicles...", "Hmm. I have no idea who that could be." });
        }
        else
        {
            s.say({ "Desmond said his walkie went crazy by a white fence.",
                    "Did you check it out? Somebody might have left a clue there." });
        }

        if(! game.bag[mon_data::IT_WALKIE])
        {
            s.say({ "Oh! Desmond's dad dropped this off for you." });
            game.bag[mon_data::IT_WALKIE] = 1;
            game.cam_next = game.day * 1440 + game.clock + 90;
            s.say({ "Fletcher got a WALKIE-TALKIE!", "Use it from the bag to radio Desmond. He might radio you too!" });
            s.speaker(faces::DESMOND);
            s.say({ "Kssht! Desmond here. Testing, testing. Can you hear me? Over!" });
            s.speaker(faces::DAD);
        }

        s.say({ "One more thing. Bobby's mom called.",
                "Bobby's lacrosse ball keeps thunking the fence, and the critters over there are all riled up.",
                "Bobby and his brother Toby live on Fairview Dr, the street west of Fawn. Go check it out!" });
        game.zone = bn::max(game.zone, 3);
        s.say({ "Fairview Dr is open now!" });
        return;
    }

    if(zone == 3)
    {
        bool note = game.clues & 4;   // trainer_data::CLUES[2]: the whistle note
        s.say({ "You beat Bobby? He's tough! That's my buddy!", "Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(note)
        {
            s.say({ "Wait. You heard a whistle by the woods at dusk? Let me see your note.", "Fweeee... Like that?",
                    "That's my CRITTER CALL! Somebody has it and is using it.", "That's why the critters keep going wild. But who would do that?" });
        }
        else
        {
            s.say({ "Bobby hears a whistle by the woods at dusk? Fweeee... Like that?",
                    "That sounds like my CRITTER CALL! Somebody has it and is using it.", "If you hear it too, write it down for me, okay?" });
        }

        s.say({ "Now, I made something new in the workshop. Super Nets!", "Wild critters have a harder time wiggling out of these." });
        game.bag[mon_data::IT_SUPER_NET] += 5;
        s.say({ "Fletcher got 5 SUPER NETS!" });
        s.say({ "One more thing. Folks at the park say the fishing lady, Miss Greta, has jumpy fish.",
                "Fawn Pond Park is down Holt Terrace, east of Fawn. Go take a look!" });
        game.zone = bn::max(game.zone, 4);
        s.say({ "Fawn Pond Park is open now!" });
        return;
    }

    if(zone == 8)
    {
        s.say({ "You beat Mr. Thornton and got the SPARK BADGE? That's my buddy!", "That's all EIGHT badges! Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(! game.bag[mon_data::IT_GOLDEN_NET] && ! game.golden_net)
        {
            s.say({ "Oh! Mr. Thornton drove by and dropped this off for you." });
            game.bag[mon_data::IT_GOLDEN_NET] = 1;
            game.golden_net = true;
            s.say({ "Fletcher got the GOLDEN NET!", "It ALWAYS catches a wild critter. Save it for a really special one." });
        }
        else
        {
            s.say({ "He gave you a GOLDEN NET? Wow. Those always work.", "Save it for a really special critter, okay?" });
        }

        s.say({ "A whistle at night, and then the critters zap his car...", "Buddy, I think I know who has my CRITTER CALL. I think you know too." });
        s.say({ "...Delaney." });
        s.say({ "Yeah. Don't be too hard on her, okay?", "I think she's been feeling left out. I've been in my workshop way too much.",
                "Your mom and I are going to have a talk with her." });
        s.say({ "Fletcher headed for the door..." });

        if(! game.finale)
        {
            // delaneyCalls: the watch buzzes. Delaney, shaky: meet me in the back yard tonight
            s.say({ "Delaney is calling!" });
            s.say({ "Fletcher? It's me...", "Meet me in the back yard. Tonight.", "One last battle." });
            game.finale = 1;
            s.say({ "Delaney sounded scared.", "Tonight... I'll go when it gets dark." });

            if(! is_night())
            {
                game.clock = 20 * 60 + 30;   // it's night when he heads out
            }

            s.say({ "The sun went down..." });
            s.say({ "It's dark out now. Delaney is waiting in the back yard.", "The back yard is right behind our house. Time to go!" });
        }

        return;
    }

    if(zone == 7)
    {
        bool clue = game.bag[mon_data::IT_STAR_WRAPPER];
        s.say({ "You found Old Conrad AND got the HOLLOW BADGE? That's my buddy!", "Nobody has talked to him in years. Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(clue)
        {
            s.say({ "Conrad saw a little girl with a bow and a whistle? Running home in the dark?", "And she dropped a treat wrapper with a purple star sticker on it..." });
            s.say({ "Dad got very quiet. He looked up the stairs for a long time." });
            s.say({ "...Buddy, thank you. You did great.", "Let me think about this one, okay? Don't worry about it for now." });
            s.say({ "Dad knows something. I can tell.", "...He's thinking the same thing I am." });
        }
        else
        {
            s.say({ "Conrad saw something in the woods at night? Ask him about it next time, okay?" });
        }

        if(game.del5 == 2)
        {
            s.say({ "Delaney says you battled by the woods. She ran up to her room and shut the door." });
        }

        if(game.del5 == 3)
        {
            s.say({ "Delaney says she beat you by the woods. She didn't even brag about it. Huh." });
        }

        if(! game.bag[mon_data::IT_MOON_CHARM])
        {
            s.say({ "Oh! Old Conrad walked all the way here and left this on the porch for you." });
            s.say({ "Here. Take my MOON CHARM. My grandpa gave it to me.", "Night critters like it. They come out to say hi when you wear it." });
            game.bag[mon_data::IT_MOON_CHARM] = 1;
            s.say({ "Fletcher got the MOON CHARM!", "Night critters show up more often now. Even the shy ones peek out in the Dark Forest by day!" });
        }

        s.say({ "One more thing. Mr. Thornton called. He lives in the biggest house on the Starlight cul-de-sac.",
                "The one with the shiny red car. He says the critters keep zapping it!",
                "He wants the best trainer in the neighborhood. That's you! It's on the west side." });
        game.zone = bn::max(game.zone, 8);
        s.say({ "The Starlight cul-de-sac is open now!" });
        return;
    }

    if(zone == 6)
    {
        bool clue = game.bag[mon_data::IT_LAP_CARD];
        s.say({ "You beat Remy and got the GOAL BADGE? That's my buddy!", "Remy is the top scorer in the whole league. Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(clue)
        {
            s.say({ "Let me see Iona's lap card. A little girl with a polka-dot bow...", "And the critters calmed right down when she walked by. Like they knew her!",
                    "A girl with a bow, again. Popsicles, little sandals, drawings of my CRITTER CALL...", "Hmm. I have an idea. But I'm not sure yet." });
            s.say({ "Should I tell Dad what I'm thinking?", "...No. It can't be her." });
        }
        else
        {
            s.say({ "Iona saw something weird on her laps? Ask her about it next time, okay?" });
        }

        if(game.del4 == 2)
        {
            s.say({ "Delaney says her partner grew into an ADULT. She told me about fifty times.", "She says you won the battle, too. She said THAT only once." });
        }

        if(game.del4 == 3)
        {
            s.say({ "Delaney says she beat you at the soccer field. Her partner is all grown up now!", "Don't worry, buddy. You'll get her next time." });
        }

        if(! game.bag[mon_data::IT_HEADLAMP])
        {
            game.bag[mon_data::IT_HEADLAMP] = 1;
            s.say({ "Fletcher got Remy's HEADLAMP!", "It turns on by itself when it gets dark. It lights up the Dark Forest, too." });
        }

        s.say({ "And Remy gave you his HEADLAMP? Perfect. You're going to need it." });
        s.say({ "Somebody heard my CRITTER CALL deep in the Dark Forest last night. The critters in there went wild.",
                "An old woodsman lives in those woods. Old Conrad. Nobody ever visits him.",
                "Kids tell spooky stories about him, but I think he's just shy.",
                "Go find him. And turn on that HEADLAMP. It's dark under those trees!" });
        game.zone = bn::max(game.zone, 7);
        s.say({ "The Dark Forest is open now!" });
        return;
    }

    if(zone == 5)
    {
        s.say({ "You found Elodie AND got the GIGGLE BADGE? That's my buddy!", "Did she tell you the squirrel joke? Ha! Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(game.bag[mon_data::IT_DRAWING_PAGE])
        {
            s.say({ "What's this drawing? Lena made a copy?", "A drawing of my CRITTER CALL? Whoever has it really likes it.",
                    "Popsicles, a bow, little sandals, and now drawings...", "Hmm. I'll have to think about that one." });
        }
        else
        {
            s.say({ "Lena saw a girl drawing a whistle at the playground? Like my CRITTER CALL?", "Next time you see Lena, ask her about it, okay?" });
        }

        if(! game.bag[mon_data::IT_LENA_MAP])
        {
            s.say({ "Oh! Clark stopped by on the way home. Lena drew this for you." });
            game.bag[mon_data::IT_LENA_MAP] = 1;
            s.say({ "Fletcher got LENA'S MAP!", "Pink marks show every prize nobody has found yet, even hidden ones! Look at the MAP in the menu." });
        }

        s.say({ "One more thing. Remy's mom called. She says the critters keep stealing the soccer balls!",
                "The soccer field is up on the north and east side. Go check it out!" });
        game.zone = bn::max(game.zone, 6);
        s.say({ "The north and east side is open now!" });
        return;
    }

    if(zone == 4)
    {
        bool sketch = game.clues & 8;   // trainer_data::CLUES[3]: the sandal sketch
        s.say({ "You beat Miss Greta and got the RIPPLE BADGE? That's my buddy!", "She has fished that pond since before I was born. Let me fix up your team." });
        s.act(ACT_HEAL);
        s.say({ "Dad patched up your critters. They feel great!" });

        if(sketch)
        {
            s.say({ "Let me see your drawing. Small sandal prints in the mud...",
                    "A popsicle stick. A bow ribbon. My CRITTER CALL at dusk. And now little sandals.",
                    "So it's a kid. A little kid. But who?" });
        }
        else
        {
            s.say({ "Miss Greta saw sandal prints by the pond? Small ones?", "Next time you're at the pier, look in the mud. Draw them for me, okay?" });
        }

        if(game.del3 == 2)
        {
            s.say({ "Delaney says you battled at the park. She says she let you win.", "...Sure she did." });
        }

        if(game.del3 == 3)
        {
            s.say({ "Delaney says she beat you at the park. Don't worry, buddy. You'll get her next time." });
        }

        if(! game.bag[mon_data::IT_GOOD_ROD])
        {
            s.say({ "Oh! Miss Greta dropped off her old fishing rod.", "I put on new line and a shiny lure. Good as new!" });
            game.bag[mon_data::IT_GOOD_ROD] = 1;
            s.say({ "Fletcher got the GOOD ROD!", "Fish off the pier at Fawn Pond. More critters bite, even rare ones!" });
        }

        s.say({ "One more thing. Clark called. Elodie and Lena are at the new playground.", "It's up on the north and west side. Go say hi!" });
        game.zone = bn::max(game.zone, 5);
        s.say({ "The north and west side is open now!" });
        return;
    }

    if(zone != 1)
    {
        return;
    }

    bool clue = game.clues & 1;   // trainer_data::CLUES[0]: the popsicle stick
    s.say({ "You beat Jonas? That's my buddy!", "Wait. Jonas rides Nina's bike because his is broken?",
            "I can fix that. Give me a minute in the shop..." });
    s.act(ACT_HEAL);
    s.act(ACT_SHOP);
    s.say({ "Dad fixed Jonas's bike! Now Nina gets her bike back." });

    if(! game.bag[mon_data::IT_BIKE])
    {
        s.say({ "And I fixed up one more bike while I was at it. Yours!", "New chain, air in the tires, and a bell that really dings." });
        game.bag[mon_data::IT_BIKE] = 1;
        s.say({ "Fletcher got a BIKE!", "Press SELECT to hop on and off." });
        s.say({ "Helmet on, and no riding in the house!" });
    }
    else
    {
        s.say({ "You already have a bike, so take these instead." });
        game.bag[mon_data::IT_SUPER_POTION] += 3;
        s.say({ "Fletcher got 3 SUPER POTIONS!" });
    }

    if(clue)
    {
        s.say({ "A pile of Critter Treats and a popsicle stick by the bunnies? Hmm.",
                "Somebody is leaving treats out to stir up the critters. But who?" });
    }
    else
    {
        s.say({ "Jonas said something is spooking the bunnies. Keep your eyes open out there, okay?" });
    }

    s.say({ "Oh! Desmond's dad called. The squirrels in the middle of Fawn are going nuts.",
            "Desmond has a walkie-talkie. Go find him!" });
    game.zone = bn::max(game.zone, 2);   // unlockZone(2)
    s.say({ "The middle of Fawn Dr is open now!" });
}

// ---------------------------------------------------------------- the clock (story.js: 1 real second = 1 game minute)

bool is_night()
{
    return game.clock >= 20 * 60 || game.clock < 6 * 60;
}

bool is_evening()
{
    return game.clock >= 18 * 60 || game.clock < 6 * 60;
}

int darkness_permille()
{
    int c = game.clock;

    if(c >= 18 * 60 && c < 20 * 60)
    {
        return (c - 18 * 60) * 550 / 120;
    }

    if(c >= 20 * 60 || c < 5 * 60)
    {
        return 550;
    }

    if(c >= 5 * 60 && c < 7 * 60)
    {
        return 550 - (c - 5 * 60) * 550 / 120;
    }

    return 0;
}

void tick_clock()
{
    if(++game.clock_frames < 60)
    {
        return;
    }

    game.clock_frames = 0;

    if(++game.clock >= 1440)
    {
        game.clock -= 1440;
        ++game.day;
    }
}

void time_label(bn::istring& out)
{
    int m = game.clock % 1440, h = m / 60;
    out.append(bn::to_string<4>((h + 11) % 12 + 1));
    out.push_back(':');
    out.push_back(char('0' + (m % 60) / 10));
    out.push_back(char('0' + m % 10));
    out.append(h < 12 ? " AM" : " PM");
}
