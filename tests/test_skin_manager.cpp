// The skin's atlas rectangles and the manager's choice. Plain numbers over a synthetic
// image, so no PNG and no display: the palette a body would wear is checked by colour.

#include "doctest.h"

#include "core/skin_manager.hpp"
#include "core/skin_pixels.hpp"

namespace {

farlands::skin::Image painted(std::uint8_t /*r*/, std::uint8_t /*g*/, std::uint8_t /*b*/) {
    farlands::skin::Image image;
    image.width = 64;
    image.height = 64;
    image.pixels.assign(static_cast<std::size_t>(64) * 64 * 4, 0);
    return image;
}

void fill(farlands::skin::Image& image, farlands::skin::Rect rect, std::uint8_t r,
          std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
    for (int y = rect.y; y < rect.y + rect.h; ++y) {
        for (int x = rect.x; x < rect.x + rect.w; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * 64 + static_cast<std::size_t>(x)) * 4;
            image.pixels[i] = r;
            image.pixels[i + 1] = g;
            image.pixels[i + 2] = b;
            image.pixels[i + 3] = a;
        }
    }
}

} // namespace

TEST_CASE("a painted face reads as its own colour") {
    farlands::skin::Image image = painted(0, 0, 0);
    CHECK(farlands::skin::layout_supported(image));
    fill(image, farlands::skin::kHeadFront, 200, 150, 100);
    const auto head = farlands::skin::mean_colour(image, farlands::skin::kHeadFront);
    CHECK(head[0] == 200);
    CHECK(head[1] == 150);
    CHECK(head[2] == 100);
    CHECK(head[3] == 255);
}

TEST_CASE("transparent texels are not averaged in") {
    farlands::skin::Image image = painted(0, 0, 0);
    fill(image, farlands::skin::kHeadFront, 200, 0, 0);
    // Half of the head's face cleared: an average that counted it would read 100.
    for (int y = 8; y < 12; ++y) fill(image, farlands::skin::Rect{8, y, 8, 1}, 0, 0, 0, 0);
    const auto head = farlands::skin::mean_colour(image, farlands::skin::kHeadFront);
    CHECK(head[0] == 200);
    CHECK(head[3] == 255);
}

TEST_CASE("an empty rectangle answers nothing") {
    farlands::skin::Image image = painted(0, 0, 0);
    const auto none = farlands::skin::mean_colour(image, farlands::skin::Rect{60, 60, 16, 16});
    CHECK(none[3] == 0);
    CHECK(farlands::skin::mean_colour(farlands::skin::Image{}, farlands::skin::kHeadFront)[3] == 0);
}

TEST_CASE("the palette takes each part from its own face") {
    farlands::skin::Image image = painted(0, 0, 0);
    fill(image, farlands::skin::kHeadFront, 10, 20, 30);
    fill(image, farlands::skin::kBodyFront, 40, 50, 60);
    fill(image, farlands::skin::kArmFront, 70, 80, 90);
    fill(image, farlands::skin::kLegFront, 100, 110, 120);
    const farlands::skin::Palette palette = farlands::skin::palette_of(image);
    CHECK(palette.head[0] == 10);
    CHECK(palette.body[1] == 50);
    CHECK(palette.arm[2] == 90);
    CHECK(palette.leg[0] == 100);
}

TEST_CASE("an unpainted part keeps the built-in colour") {
    farlands::skin::Image image = painted(0, 0, 0);
    fill(image, farlands::skin::kHeadFront, 10, 20, 30);
    const farlands::skin::Palette palette = farlands::skin::palette_of(image);
    const farlands::skin::Palette builtin{};
    CHECK(palette.body == builtin.body);
    CHECK(palette.leg == builtin.leg);
    CHECK(palette.head != builtin.head);
}

TEST_CASE("a small image has no layout and keeps the built-in palette") {
    farlands::skin::Image image;
    image.width = 32;
    image.height = 32;
    image.pixels.assign(32 * 32 * 4, 255);
    CHECK_FALSE(farlands::skin::layout_supported(image));
    CHECK(farlands::skin::palette_of(image).head == farlands::skin::Palette{}.head);
}

TEST_CASE("the manager prefers the named skin, then the shipped one") {
    using farlands::skin::Choice;
    const std::vector<Choice> files{{"alex", "userdata/skins/alex.png", true},
                                    {"skin", "assets/textures/skin.png", false},
                                    {"steve", "userdata/skins/steve.png", true}};
    CHECK(farlands::skin::choose(files, "alex").name == "alex");
    CHECK(farlands::skin::choose(files, "skin").path == "assets/textures/skin.png");
    CHECK(farlands::skin::choose(files, "").name == "skin");
    CHECK(farlands::skin::choose(files, "nobody").name == "skin");
    const std::vector<Choice> only_user{{"alex", "userdata/skins/alex.png", true}};
    CHECK(farlands::skin::choose(only_user, "steve").name == "alex");
    const Choice none = farlands::skin::choose({}, "alex");
    CHECK(none.name == "builtin");
    CHECK(none.path.empty());
}

TEST_CASE("the face grid is eight by eight texels of the head") {
    farlands::skin::Image image = painted(0, 0, 0);
    fill(image, farlands::skin::Rect{8, 8, 1, 1}, 255, 0, 0);
    const auto face = farlands::skin::face_texels(image, farlands::skin::kHeadFront);
    CHECK(face.size() == 64);
    CHECK(face[0][0] == 255);
    CHECK(face[0][3] == 255);
    CHECK(face[1][3] == 0);
}

TEST_CASE("an HD skin scales the same rectangles") {
    const farlands::skin::Rect doubled = farlands::skin::scaled(farlands::skin::kHeadFront, 128);
    CHECK(doubled.x == 16);
    CHECK(doubled.w == 16);
    CHECK(farlands::skin::scaled(farlands::skin::kHeadFront, 64).x == 8);
}
