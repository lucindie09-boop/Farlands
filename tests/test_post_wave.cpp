// Brief 42's rules: the invert, the sepia and the anime's arithmetic, and the sheen band and
// the section shadow. Plain numbers, no frame and no window.

#include "doctest.h"

#include "render/screen_effect_passes.hpp"
#include "ui/sheen_math.hpp"

#include <cmath>
#include <string>

namespace passes = VoxelEngine::screen_effect_passes;
namespace sheen = farlands::ui::sheen;

namespace {

bool near(float a, float b, float tolerance = 1.0e-4f) {
    return std::fabs(a - b) <= tolerance;
}

} // namespace

TEST_CASE("the invert is the picture at zero and its negative at one") {
    CHECK(near(passes::invert_channel(0.25f, 1.0f), 0.75f));
    CHECK(near(passes::invert_channel(0.25f, 0.0f), 0.25f));
    // Halfway is the middle of the two, which is a washed grade and not a half-negative.
    CHECK(near(passes::invert_channel(0.25f, 0.5f), 0.5f));
    // The slider's range is the shader's own `hint_range(0, 1)`.
    CHECK(near(passes::invert_channel(0.25f, 2.0f), 0.75f));
    CHECK(near(passes::invert_channel(0.25f, -1.0f), 0.25f));
    const passes::Rgb out = passes::invert({0.1f, 0.5f, 0.9f}, 1.0f);
    CHECK(near(out.r, 0.9f));
    CHECK(near(out.g, 0.5f));
    CHECK(near(out.b, 0.1f));
}

TEST_CASE("the luma weights add up to one") {
    CHECK(near(passes::luma({1.0f, 1.0f, 1.0f}), 1.0f));
    CHECK(near(passes::luma({0.0f, 0.0f, 0.0f}), 0.0f));
    // Green carries most of a brightness, which is why the sepia's ramp reads as a photograph.
    CHECK(passes::luma({0.0f, 1.0f, 0.0f}) > passes::luma({1.0f, 0.0f, 0.0f}));
}

TEST_CASE("the sepia sends a grey onto a brown ramp") {
    // A white frame keeps its red above its green above its blue: the ramp is warm, not grey.
    const passes::Rgb white = passes::sepia_tone({1.0f, 1.0f, 1.0f});
    CHECK(white.r > white.g);
    CHECK(white.g > white.b);
    // The chroma lift pushes it past the raw matrix's own 1.351.
    CHECK(white.r > 1.351f);
    // Black stays black, and a mid grey comes out with the same order.
    const passes::Rgb black = passes::sepia_tone({0.0f, 0.0f, 0.0f});
    CHECK(near(black.r, 0.0f));
    const passes::Rgb grey = passes::sepia_tone({0.5f, 0.5f, 0.5f});
    CHECK(grey.r > grey.g);
    CHECK(grey.g > grey.b);
}

TEST_CASE("a sepia of amount zero is the frame itself") {
    const passes::Rgb here{0.2f, 0.6f, 0.4f};
    const passes::Rgb none = passes::sepia(here, 0.0f);
    CHECK(near(none.r, here.r));
    CHECK(near(none.g, here.g));
    CHECK(near(none.b, here.b));
    // At one it is the tone, and the two differ: a sepia that returned its input would pass a
    // test of the amount alone.
    const passes::Rgb full = passes::sepia(here, 1.0f);
    const passes::Rgb toned = passes::sepia_tone(here);
    CHECK(near(full.r, toned.r));
    CHECK(!near(full.r, here.r));
}

TEST_CASE("the anime's bands are the slider's rounded value, held in range") {
    CHECK(passes::band_count(5.0f) == 5);
    CHECK(passes::band_count(5.4f) == 5);
    CHECK(passes::band_count(5.5f) == 6);
    CHECK(passes::band_count(0.0f) == passes::kMinBands);
    CHECK(passes::band_count(99.0f) == passes::kMaxBands);
}

TEST_CASE("a brightness belongs to the flat it is inside, and one is the last flat") {
    CHECK(passes::band_of(0.0f, 5) == 0);
    CHECK(passes::band_of(0.19f, 5) == 0);
    CHECK(passes::band_of(0.2f, 5) == 1);
    CHECK(passes::band_of(0.5f, 2) == 1);
    // Exactly one is the top flat, not one past the array.
    CHECK(passes::band_of(1.0f, 5) == 4);
    // Out of range inputs are clamped rather than read out of the flats.
    CHECK(passes::band_of(-1.0f, 5) == 0);
    CHECK(passes::band_of(2.0f, 5) == 4);
}

TEST_CASE("a flat is drawn at its own middle") {
    CHECK(near(passes::band_brightness(0, 5), 0.1f));
    CHECK(near(passes::band_brightness(4, 5), 0.9f));
    CHECK(near(passes::band_brightness(-3, 5), 0.1f));
    CHECK(near(passes::band_brightness(99, 2), 0.75f));
}

TEST_CASE("shading zero keeps the gradient and shading one is the flat") {
    // At zero the frame's own brightness is returned unchanged, whatever the bands.
    CHECK(near(passes::shaded(0.37f, 5, 0.0f), 0.37f));
    CHECK(near(passes::shaded(1.0f, 5, 0.0f), 1.0f));
    // At one the value lands on a flat: 0.05 is early in the first of five, so the flat starts
    // at 0 and the step has not risen yet.
    CHECK(near(passes::shaded(0.05f, 5, 1.0f), 0.0f));
    // 0.3 is halfway into the second flat: past the soft third, so a quarter of the way up
    // that flat, which is 0.25 of the frame.
    CHECK(near(passes::shaded(0.3f, 5, 1.0f), 0.25f));
    // Half shading is halfway between the frame and the flat.
    CHECK(near(passes::shaded(0.3f, 5, 0.5f), 0.275f));
}

TEST_CASE("the flatten takes the flattest of the four windows") {
    const float spread[4] = {3.0f, 1.0f, 2.0f, 4.0f};
    CHECK(passes::flattest(spread, 4) == 1);
    // A tie is the first window, so a flat patch picks the same corner every pixel.
    const float tied[4] = {2.0f, 2.0f, 2.0f, 2.0f};
    CHECK(passes::flattest(tied, 4) == 0);
    const float two[2] = {5.0f, 0.5f};
    CHECK(passes::flattest(two, 2) == 1);
    CHECK(passes::flattest(nullptr, 4) == -1);
    CHECK(passes::flattest(spread, 0) == -1);
}

TEST_CASE("the colour punch stretches a colour away from its own grey") {
    const passes::Rgb grey{0.4f, 0.4f, 0.4f};
    // A grey is already every colour at once; punching it cannot move it.
    const passes::Rgb punched = passes::punch(grey, 1.8f);
    CHECK(near(punched.r, 0.4f));
    // At one the frame is itself.
    const passes::Rgb red{0.8f, 0.2f, 0.1f};
    const passes::Rgb same = passes::punch(red, 1.0f);
    CHECK(near(same.r, red.r));
    CHECK(near(same.g, red.g));
    // Past one the red rises and the blue falls: the hue is stretched, not moved.
    const passes::Rgb strong = passes::punch(red, 1.5f);
    CHECK(strong.r > red.r);
    CHECK(strong.b < red.b);
}

TEST_CASE("the ink rises from nothing to full over a band and a half") {
    CHECK(near(passes::ink(0.0f), 0.0f));
    CHECK(near(passes::ink(0.35f), 0.0f));
    CHECK(near(passes::ink(1.6f), 1.0f));
    CHECK(near(passes::ink(4.0f), 1.0f));
    // Halfway along the ramp the smoothstep is a half.
    CHECK(near(passes::ink(0.975f), 0.5f));
}

TEST_CASE("the ink is multiplied in and never reaches black") {
    const passes::Rgb white{1.0f, 1.0f, 1.0f};
    const passes::Rgb plain = passes::inked(white, 0.0f);
    CHECK(near(plain.r, 1.0f));
    const passes::Rgb full = passes::inked(white, 1.0f);
    CHECK(near(full.r, passes::kInkDarkest));
    // Half the ink keeps more than half the colour, because the darkest is not zero.
    const passes::Rgb half = passes::inked(white, 0.5f);
    CHECK(half.r > 0.5f);
    CHECK(half.r < 1.0f);
}

TEST_CASE("the bend leaves the eye's own column alone and pulls the far field in") {
    namespace bend = VoxelEngine::screen_effect_passes::bend;
    // Nothing to bend directly under the eye, and the direction it needs is undefined there.
    CHECK(near(bend::closed(0.0f, 256.0f, 1.0f), 0.0f));
    CHECK(near(bend::lift(0.0f, 256.0f, 1.0f, 1.0f), 0.0f));
    // With the amount at zero the map is the identity, which is how the effect ships.
    CHECK(near(bend::closed(100.0f, 256.0f, 0.0f), 100.0f));
    CHECK(near(bend::lift(100.0f, 256.0f, 0.0f, 1.0f), 0.0f));
    // Full bend pulls a distance in, and never past a quarter turn of the cylinder.
    CHECK(bend::closed(100.0f, 256.0f, 1.0f) < 100.0f);
    CHECK(bend::closed(1000000.0f, 256.0f, 1.0f) < 1.5708f * 256.0f + 1.0f);
    // The map stays monotone: two vertices at different distances cannot trade places.
    CHECK(bend::closed(200.0f, 256.0f, 1.0f) > bend::closed(100.0f, 256.0f, 1.0f));
    // The lift levels off at rise * radius rather than running away.
    CHECK(bend::lift(1000000.0f, 256.0f, 1.0f, 1.0f) < 256.0f);
    CHECK(bend::lift(1000000.0f, 256.0f, 1.0f, 1.0f) > 255.0f);
}

TEST_CASE("a bent position rises and closes in, and the eye's own point does not move") {
    namespace bend = VoxelEngine::screen_effect_passes::bend;
    const bend::Point eye{0.0f, 254.0f, 0.0f};
    const bend::Point under = bend::position(eye, eye, 256.0f, 1.0f, 1.0f, 0.0f, 0.0f);
    CHECK(near(under.x, 0.0f));
    CHECK(near(under.y, 254.0f));
    // A point a hundred blocks out climbs and comes closer to the eye's column.
    const bend::Point far{100.0f, 254.0f, 0.0f};
    const bend::Point moved = bend::position(far, eye, 256.0f, 1.0f, 1.0f, 0.0f, 0.0f);
    CHECK(moved.y > far.y);
    CHECK(moved.x < far.x);
    CHECK(moved.x > 0.0f);
    // Off, it is the point it was given.
    const bend::Point still = bend::position(far, eye, 256.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    CHECK(near(still.x, far.x));
    CHECK(near(still.y, far.y));
    // The water's ripple moves the point sideways, and only when it is asked for.
    const bend::Point rippled = bend::position(far, eye, 256.0f, 1.0f, 1.0f, 0.5f, 1.0f);
    CHECK(!near(rippled.x, moved.x));
}

TEST_CASE("the three passes keep the file's order") {
    CHECK(passes::kPassCount == 3);
    CHECK(std::string(passes::kPassIds[0]) == "invert");
    CHECK(std::string(passes::kPassIds[1]) == "sepia");
    CHECK(std::string(passes::kPassIds[2]) == "anime");
}

TEST_CASE("a band is measured along the tilt, and a negative position wraps") {
    CHECK(near(sheen::axis(2.0f, 3.0f, -0.9f), 1.2f));
    CHECK(near(sheen::wrapped(0.25f), 0.25f));
    CHECK(near(sheen::wrapped(1.25f), 0.25f));
    CHECK(near(sheen::wrapped(-0.25f), 0.75f));
    // A full period back to the same place.
    CHECK(near(sheen::wrapped(-2.25f), 0.75f));
}

TEST_CASE("the band has a body, a soft rise and a soft fall, and dark on both sides") {
    // At the very start of the period the band has not risen yet.
    CHECK(near(sheen::band_body(0.0f, sheen::kDuty), 0.0f));
    // Its middle is full light.
    CHECK(near(sheen::band_body(0.14f, sheen::kDuty), 1.0f));
    // Past its fall it is dark again, and the next period is another band.
    CHECK(near(sheen::band_body(sheen::kDuty + sheen::kFall, sheen::kDuty), 0.0f));
    // Halfway up the rise it is between, and the smoothstep makes it exactly a half.
    CHECK(near(sheen::band_body(sheen::kRise * 0.5f, sheen::kDuty), 0.5f));
}

TEST_CASE("a card's band depends on where the pixel is and how long the run has been going") {
    // The first frame, at the card's origin, with no warp: the band starts there.
    CHECK(near(sheen::band_at(0.0f, 0.0f, 200.0f, 0.0f, 2.0f, 0.0f), 0.0f));
    // A point a quarter period along the axis is inside the band's body.
    const float along = sheen::kPeriod * 2.0f * 0.14f;
    CHECK(sheen::band_at(0.0f, along, 200.0f, 0.0f, 2.0f, 0.0f) > 0.9f);
    // A second later the band has moved on: the same point is past it.
    CHECK(sheen::band_at(0.0f, along, 200.0f, 1.0f, 2.0f, 0.0f) !=
          sheen::band_at(0.0f, along, 200.0f, 0.0f, 2.0f, 0.0f));
    // A zero-sized card is no band at all rather than a division by zero.
    CHECK(near(sheen::band_at(0.0f, 0.0f, 0.0f, 0.5f, 2.0f, 0.0f), 0.0f));
}

TEST_CASE("a band's colour runs from the deep tone to the pale one") {
    float dark[3] = {};
    float bright[3] = {};
    sheen::band_colour(0.0f, dark);
    sheen::band_colour(1.0f, bright);
    // At the tail the band contributes nothing, whatever its deep tone is.
    CHECK(near(dark[0], 0.0f));
    // At its head it is the pale tone at the shader's own strength.
    CHECK(near(bright[2], sheen::kPale[2] * sheen::kStrength));
    CHECK(bright[0] > dark[0]);
}

TEST_CASE("the section's shadow panel is the section grown by the blur, and dropped") {
    const sheen::Rect section{10.0f, 20.0f, 100.0f, 50.0f};
    const sheen::Rect panel = sheen::shadow_panel(section, sheen::kShadowBlur,
                                                  sheen::kShadowOffset);
    CHECK(near(panel.x, -10.0f));
    CHECK(near(panel.y, 0.0f));
    CHECK(near(panel.w, 140.0f));
    CHECK(near(panel.h, 94.0f));
}

TEST_CASE("the shadow is the plate inside the panel and fades out over the blur") {
    const sheen::Rect panel{0.0f, 0.0f, 100.0f, 60.0f};
    // The middle of the panel is the plate itself.
    CHECK(near(sheen::shadow_at(50.0f, 30.0f, panel, sheen::kShadowBlur, sheen::kShadowAlpha),
               sheen::kShadowAlpha));
    // Past the blur there is nothing left.
    CHECK(near(sheen::shadow_at(50.0f, 200.0f, panel, sheen::kShadowBlur, sheen::kShadowAlpha),
               0.0f));
    // Half a blur out is between the two.
    const float half = sheen::shadow_at(50.0f, 60.0f + sheen::kShadowBlur * 0.5f, panel,
                                        sheen::kShadowBlur, sheen::kShadowAlpha);
    CHECK(half > 0.0f);
    CHECK(half < sheen::kShadowAlpha);
}

TEST_CASE("a rounded distance takes the corner radius out of both half extents") {
    const sheen::Rect panel{0.0f, 0.0f, 100.0f, 100.0f};
    // A square corner is further from the box than a rounded one, at the same pixel.
    const float square = sheen::box_distance(0.0f, 0.0f, panel, 0.0f);
    const float rounded = sheen::box_distance(0.0f, 0.0f, panel, 20.0f);
    CHECK(rounded > square);
}
