#include "doctest.h"

#include "ui/chat_command.hpp"

#include <string>

using farlands::ui::chat_command::Command;
using farlands::ui::chat_command::Kind;
using farlands::ui::chat_command::parse;

TEST_CASE("chat command: a line without a slash is the player speaking") {
    const Command line = parse("hello there");
    CHECK(line.kind == Kind::kNone);
    CHECK(line.error.empty());
}

TEST_CASE("chat command: the four commands that need no argument parse by name") {
    CHECK(parse("/help").kind == Kind::kHelp);
    CHECK(parse("/version").kind == Kind::kVersion);
    CHECK(parse("/clearchat").kind == Kind::kClearChat);
    CHECK(parse("/clearinv").kind == Kind::kClearInventory);
    CHECK(parse("/coords").kind == Kind::kCoords);
    // The name is case-insensitive, and the slash is not repeated in the answer.
    CHECK(parse("/HELP").kind == Kind::kHelp);
}

TEST_CASE("chat command: /give defaults to one and refuses a bad count") {
    const Command one = parse("/give stone");
    CHECK(one.kind == Kind::kGive);
    CHECK(one.block == "stone");
    CHECK(one.count == 1);

    const Command many = parse("/give oak_planks 16");
    CHECK(many.count == 16);

    CHECK(parse("/give").error == "Usage: /give <block> [count]");
    // Any positive count is taken, which is what the game does: 65 is as good as 1.
    CHECK(parse("/give stone 65").count == 65);
    CHECK(parse("/give stone 1000").count == 1000);
    // 0, a fraction and a word are all refusals, and none of them is a quiet 0 or 1.
    CHECK(parse("/give stone 0").error == "Count must be a positive number.");
    CHECK(parse("/give stone 1.5").error == "Count must be a positive number.");
    CHECK(parse("/give stone lots").error == "Count must be a positive number.");
}

TEST_CASE("chat command: /tp takes three coordinates and an optional facing") {
    const Command plain = parse("/tp 12 -3 7.5");
    CHECK(plain.kind == Kind::kTeleport);
    CHECK(plain.x == doctest::Approx(12.0));
    CHECK(plain.y == doctest::Approx(-3.0));
    CHECK(plain.z == doctest::Approx(7.5));
    CHECK_FALSE(plain.turn);
    CHECK(plain.ok());

    const Command facing = parse("/tp 0 70 0 90 -45");
    CHECK(facing.turn);
    CHECK(facing.yaw == doctest::Approx(90.0));
    CHECK(facing.pitch == doctest::Approx(-45.0));
    CHECK(facing.ok());

    CHECK(parse("/tp 1 2").error == "Usage: /tp <x> <y> <z> [yaw] [pitch]");
    CHECK(parse("/tp up 2 3").error == "Invalid coordinates.");
    CHECK(parse("/tp 1 2 3 north").error == "Invalid yaw or pitch (degrees).");
    CHECK(parse("/tp 1 2 3 0 91").error ==
          "Pitch is degrees, -90 straight down to 90 straight up.");
}

TEST_CASE("chat command: /fly's number is a multiplier, not a count") {
    const Command toggle = parse("/fly");
    CHECK(toggle.kind == Kind::kFly);
    CHECK_FALSE(toggle.speed_given);

    const Command fast = parse("/fly 2.5");
    CHECK(fast.speed_given);
    CHECK(fast.speed == doctest::Approx(2.5));

    CHECK(parse("/fly 0").error == "Speed must be a positive number.");
    CHECK(parse("/fly -1").error == "Speed must be a positive number.");
    CHECK(parse("/fly quick").error == "Speed must be a positive number.");
}

TEST_CASE("chat command: /summon names a mob, clamps the amount to the game's cap") {
    const Command one = parse("/summon goblin");
    CHECK(one.kind == Kind::kSummon);
    CHECK(one.mob == "goblin");
    CHECK(one.amount == 1);

    const Command named = parse("/summon GOBLIN 5");
    CHECK(named.mob == "goblin");
    CHECK(named.amount == 5);

    // The game's kSummonMax, not a number restated here.
    CHECK(parse("/summon goblin 99999").amount == farlands::ui::chat_command::kSummonMax);

    CHECK(parse("/summon").error == "Usage: /summon <mob> [amount]");
    CHECK(parse("/summon goblin 0").error == "Amount must be at least 1.");
    CHECK(parse("/summon goblin many").error == "Amount must be at least 1.");
}

TEST_CASE("chat command: /up rises one block unless a distance is given") {
    const Command one = parse("/up");
    CHECK(one.kind == Kind::kUp);
    CHECK(one.rise == doctest::Approx(1.0));

    CHECK(parse("/up 3.5").rise == doctest::Approx(3.5));
    // Zero, a negative and a word are refusals, and a taken cell is a later answer.
    CHECK(parse("/up 0").error == "Distance must be a positive number of blocks.");
    CHECK(parse("/up -2").error == "Distance must be a positive number of blocks.");
    CHECK(parse("/up far").error == "Distance must be a positive number of blocks.");
}

TEST_CASE("chat command: /time takes the game's six names, or a speed") {
    const Command noon = parse("/time set noon");
    CHECK(noon.kind == Kind::kTime);
    CHECK(noon.time_form == "noon");
    CHECK_FALSE(noon.time_speed);
    // The name is case-insensitive, as the game lower-cases the word too.
    CHECK(parse("/time set MIDNIGHT").time_form == "midnight");

    const Command read = parse("/time speed");
    CHECK(read.time_speed);
    CHECK(read.time_read);

    const Command fast = parse("/time speed 2.5");
    CHECK(fast.time_speed);
    CHECK_FALSE(fast.time_read);
    CHECK(fast.speed == doctest::Approx(2.5));

    CHECK(parse("/time").error == farlands::ui::chat_command::kTimeUsage);
    CHECK(parse("/time warp").error == farlands::ui::chat_command::kTimeUsage);
    CHECK(parse("/time set").error == farlands::ui::chat_command::kTimeUsage);
    CHECK(parse("/time set lunch").error ==
          "Unknown time: lunch (dawn, day, noon, dusk, night, midnight)");
    CHECK(parse("/time speed 0").error == "Speed must be a positive number.");
}

TEST_CASE("chat command: /locatebiome, /clearmobs, /genstats and /texturepack") {
    CHECK(parse("/locatebiome hills").biome == "hills");
    CHECK(parse("/LOCATEBIOME Hills").kind == Kind::kLocateBiome);
    CHECK(parse("/locatebiome").error == "Usage: /locatebiome <biome>");

    CHECK(parse("/clearmobs").kind == Kind::kClearMobs);

    CHECK(parse("/genstats").kind == Kind::kGenStats);
    CHECK_FALSE(parse("/genstats").reset);
    CHECK(parse("/genstats reset").reset);
    CHECK(parse("/genstats reset now").error == "Usage: /genstats [reset]");

    // No name lists the packs; off and clear are the two words the game clears with.
    CHECK(parse("/texturepack").list_pack);
    CHECK(parse("/texturepack off").clear_pack);
    CHECK(parse("/texturepack clear").clear_pack);
    const Command named = parse("/texturepack DemoPack");
    CHECK_FALSE(named.list_pack);
    CHECK_FALSE(named.clear_pack);
    CHECK(named.pack == "DemoPack");
}

TEST_CASE("chat command: an unknown command keeps the game's wording") {
    const Command unknown = parse("/nope");
    CHECK(unknown.kind == Kind::kUnknown);
    CHECK(unknown.error == "Unknown command: /nope (type /help)");
    CHECK_FALSE(unknown.ok());
}
