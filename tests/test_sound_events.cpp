// The three sounds the game ships and which event plays which: the table V1 plays from.

#include "doctest.h"

#include "core/sound_events.hpp"

#include <cstring>

using farlands::core::sound::Clip;
using farlands::core::sound::Event;
using farlands::core::sound::kClipCount;
using farlands::core::sound::path_of;
using farlands::core::sound::sound_for;

TEST_CASE("a placement bips, a break pops and a foot fall clops") {
    CHECK(sound_for(Event::Place).clip == Clip::Bip);
    CHECK(sound_for(Event::Break).clip == Clip::Pop);
    CHECK(sound_for(Event::Step).clip == Clip::Clop);
}

TEST_CASE("a sound names one of the tree's three files") {
    CHECK(kClipCount == 3);
    // The file list under `assets/sounds/` is exactly these three, so a sound's path and its clip's
    // path are the same string.
    CHECK(std::strcmp(sound_for(Event::Place).path, "assets/sounds/bip.mp3") == 0);
    CHECK(std::strcmp(sound_for(Event::Break).path, "assets/sounds/pop.mp3") == 0);
    CHECK(std::strcmp(sound_for(Event::Step).path, "assets/sounds/clop.mp3") == 0);
    CHECK(std::strcmp(sound_for(Event::Place).path, path_of(Clip::Bip)) == 0);
    CHECK(std::strcmp(path_of(Clip::Clop), "assets/sounds/clop.mp3") == 0);
    CHECK(std::strcmp(path_of(Clip::Pop), "assets/sounds/pop.mp3") == 0);
}

TEST_CASE("the foot fall is the quiet one, because it is the one that repeats") {
    const float step = sound_for(Event::Step).volume;
    CHECK(step > 0.0f);
    CHECK(step < 1.0f);
    CHECK(sound_for(Event::Place).volume == 1.0f);
    CHECK(sound_for(Event::Break).volume == 1.0f);
    CHECK(step < sound_for(Event::Place).volume);
}
