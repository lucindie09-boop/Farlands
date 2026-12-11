// The screen-effect registry and stack: the order, the kinds and the clamp.
//
// The registry reads the same `data/shaders.json` the game reads. The text here is a small
// copy of its shape, not the file: a test that read `data/` would fail wherever the data is
// not, and the loader's own rules are what is pinned.

#include "doctest.h"

#include "render/screen_effects.hpp"

using farlands::render::effects::Effect;
using farlands::render::effects::Kind;
using farlands::render::effects::Registry;
using farlands::render::effects::Stack;

namespace {

constexpr const char* kShaders = R"({
  "kinds": [ { "kind": "screen", "name": "Screen Shaders" } ],
  "shaders": [
    { "id": "hurt", "name": "Hurt", "kind": "screen", "enabled": true },
    { "id": "bend", "name": "Bend", "kind": "vertex", "enabled": false },
    { "id": "anime", "name": "Hand Drawn", "kind": "world", "enabled": true },
    { "id": "shake", "name": "Camera Shake", "kind": "camera", "enabled": false },
    { "id": "plain", "name": "No Kind", "enabled": false },
    { "id": "typo", "name": "Bad Kind", "kind": "screne", "enabled": true }
  ]
})";

} // namespace

TEST_CASE("screen effects: the six kinds parse by the file's own names") {
    CHECK(farlands::render::effects::kind_from_name("screen") == Kind::kScreen);
    CHECK(farlands::render::effects::kind_from_name("vertex") == Kind::kVertex);
    CHECK(farlands::render::effects::kind_from_name("texture") == Kind::kTexture);
    CHECK(farlands::render::effects::kind_from_name("world") == Kind::kWorld);
    CHECK(farlands::render::effects::kind_from_name("filter") == Kind::kFilter);
    CHECK(farlands::render::effects::kind_from_name("camera") == Kind::kCamera);
    CHECK(farlands::render::effects::kind_from_name("screne") == Kind::kCount);
    CHECK(farlands::render::effects::kind_draws(Kind::kScreen));
    CHECK(farlands::render::effects::kind_draws(Kind::kWorld));
    CHECK_FALSE(farlands::render::effects::kind_draws(Kind::kCamera));
    // A screen pass is the top of the world and a world pass under it, as the game's z values.
    CHECK(farlands::render::effects::pass_depth(Kind::kWorld) == -1);
    CHECK(farlands::render::effects::pass_depth(Kind::kScreen) == 0);
    CHECK(farlands::render::effects::pass_depth(Kind::kCamera) == 1);
}

TEST_CASE("screen effects: the registry keeps file order, defaults a missing kind, drops a typo") {
    Registry registry;
    CHECK(registry.load_text(kShaders));
    CHECK(registry.size() == 5);
    CHECK(registry.effects()[0].id == "hurt");
    CHECK(registry.effects()[1].id == "bend");
    CHECK(registry.effects()[2].id == "anime");
    CHECK(registry.effects()[3].id == "shake");
    // `crt` and `phosphor` are written without a kind in data/shaders.json, and the game reads
    // `get("kind", "screen")`: a missing kind is a screen pass, not a row that disappears.
    CHECK(registry.effects()[4].id == "plain");
    CHECK(registry.find("plain")->kind == Kind::kScreen);
    CHECK(registry.find("typo") == nullptr);
    CHECK(registry.find("nope") == nullptr);
    CHECK(registry.find("hurt") != nullptr);
    CHECK(registry.find("hurt")->enabled);
    CHECK_FALSE(registry.find("bend")->enabled);
}

TEST_CASE("screen effects: the enabled list keeps the file's order") {
    Registry registry;
    CHECK(registry.load_text(kShaders));
    const auto on = registry.enabled_in_order();
    CHECK(on.size() == 2);
    if (on.size() == 2) {
        CHECK(on[0]->id == "hurt");
        CHECK(on[1]->id == "anime");
    }
    CHECK(registry.set_enabled("bend", true));
    CHECK(registry.enabled_in_order().size() == 3);
    CHECK_FALSE(registry.set_enabled("typo", true));
}

TEST_CASE("screen effects: strength clamps and the stack copies, removes and orders") {
    Registry registry;
    CHECK(registry.load_text(kShaders));
    CHECK(registry.set_strength("hurt", 2.5f));
    CHECK(registry.find("hurt")->strength == 1.0f);
    CHECK(registry.set_strength("hurt", -1.0f));
    CHECK(registry.find("hurt")->strength == 0.0f);
    CHECK(registry.set_strength("bend", 0.5f));

    Stack stack;
    CHECK(stack.fill_from(registry) == 2);
    CHECK(stack.order().size() == 2);
    CHECK(stack.order()[0] == "hurt");
    CHECK(stack.order()[1] == "anime");
    Effect extra;
    extra.id = "filter_extra";
    extra.kind = Kind::kFilter;
    CHECK(stack.push(extra));
    CHECK(stack.size() == 3);
    if (stack.size() == 3) {
        CHECK(stack.order()[2] == "filter_extra");
        CHECK(stack.set_strength("filter_extra", 4.0f));
        CHECK(stack.entries()[2].strength == 1.0f);
    }
    CHECK(stack.remove("hurt"));
    CHECK(stack.size() == 2);
    if (stack.size() == 2) CHECK(stack.order()[0] == "anime");
    CHECK_FALSE(stack.remove("hurt"));
    Effect bad;
    bad.kind = Kind::kCount;
    CHECK_FALSE(stack.push(bad));
    stack.clear();
    CHECK(stack.empty());
}
