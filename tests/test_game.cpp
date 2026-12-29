#include <cmath>
#include <utility>
#include <vector>

#include "illyria/game/battle.h"
#include "illyria/game/camera.h"
#include "illyria/game/gestures.h"
#include "test.h"

using namespace illyria::game;

namespace {
Camera flatCamera() {
    Camera c;
    c.setBounds(1024);
    c.setViewport(800, 600);
    c.setHeightFn([](float, float) { return 0.0f; });
    c.lookAt(512, 512, 200);
    return c;
}
}  // namespace

TEST(camera_projects_and_picks_consistently) {
    Camera c = flatCamera();
    float px, py;
    CHECK(c.project(c.target(), px, py));
    CHECK_NEAR(px, 400, 0.5);
    CHECK_NEAR(py, 300, 0.5);
    V3 hit;
    CHECK(c.pickGround(400, 300, hit));
    CHECK_NEAR(hit.x, 512, 0.5);
    CHECK_NEAR(hit.y, 512, 0.5);
    CHECK(c.pickGround(100, 450, hit));
    CHECK(c.project(hit, px, py));
    CHECK_NEAR(px, 100, 0.5);
    CHECK_NEAR(py, 450, 0.5);
}

TEST(gestures_drag_pans_and_keeps_ground_under_finger) {
    Camera c = flatCamera();
    int taps = 0;
    Gestures g(c, [&](float, float) { ++taps; });
    V3 before;
    c.pickGround(300, 300, before);
    g.pointer(PointerEvent::Down, 1, 300, 300, 0, 0);
    g.pointer(PointerEvent::Move, 1, 350, 320, 0, 50);
    g.pointer(PointerEvent::Move, 1, 420, 340, 0, 100);
    g.pointer(PointerEvent::Up, 1, 420, 340, 0, 150);
    V3 after;
    c.pickGround(420, 340, after);
    CHECK_NEAR(after.x, before.x, 0.5);
    CHECK_NEAR(after.y, before.y, 0.5);
    CHECK(taps == 0);
}

TEST(gestures_tap_and_pinch) {
    Camera c = flatCamera();
    int taps = 0;
    Gestures g(c, [&](float, float) { ++taps; });
    g.pointer(PointerEvent::Down, 1, 200, 200, 0, 0);
    g.pointer(PointerEvent::Up, 1, 203, 201, 0, 120);
    CHECK(taps == 1);

    const float d0 = c.distance();
    g.pointer(PointerEvent::Down, 1, 300, 300, 0, 1000);
    g.pointer(PointerEvent::Down, 2, 500, 300, 0, 1000);
    g.pointer(PointerEvent::Move, 2, 600, 300, 0, 1050);  // fingers spread 200 -> 300 px
    g.pointer(PointerEvent::Up, 2, 600, 300, 0, 1100);
    g.pointer(PointerEvent::Up, 1, 300, 300, 0, 1100);
    for (int i = 0; i < 120; ++i) c.advance(0.016f);  // the zoom glides
    CHECK_NEAR(c.distance(), d0 / 1.5f, 0.5);
    CHECK(taps == 1);  // ending a pinch is not a tap
}

TEST(battle_runs_and_player_can_command_a_squad) {
    Battle b(42);
    CHECK(b.outcome() == 0);
    // Every unit type in the game is on the field (but the retired legion, the creatures of the wild, who are met in a conquest, and, while they are out, the fliers:
    // units.h unitAvailable; their places are the ground stand-ins').
    std::vector<bool> seen(illyria::sim::kUnitTypeCount, false);
    for (const Squad& s : b.squads()) seen[static_cast<int>(s.type)] = true;
    for (int t = 0; t < static_cast<int>(illyria::sim::UnitType::Wight); ++t) CHECK(seen[static_cast<size_t>(t)] == illyria::sim::unitAvailable(static_cast<illyria::sim::UnitType>(t)));

    Camera c;
    c.setBounds(Battle::kWorldSize);
    c.setViewport(800, 600);
    c.setHeightFn([&](float x, float y) { return b.heightAt(x, y); });
    // Select the Grey Watch by tapping its centre, then send it 40 m north.
    const int watchIndex = 1;
    const Squad& watch = b.squads()[watchIndex];
    CHECK(watch.name == "The Grey Watch");
    c.lookAt(b.squadCentre(watch).x, b.squadCentre(watch).y, 80);
    float px, py;
    CHECK(c.project(b.squadCentre(watch), px, py));
    // One tap: that soldier alone; again: every heavy infantryman in view (the Watch).
    b.tap(c, px, py, 1.0f);
    CHECK(b.selectedAlive().size() == 1);
    CHECK(b.squadOf(b.selectedAlive().front()) == watchIndex);
    b.tap(c, px, py, 1.0f);
    CHECK(b.selectedSquad() == watchIndex);
    const V3 start = b.squadCentre(watch);
    V3 goal = start + V3{0, 40, 0};
    goal.z = b.heightAt(goal.x, goal.y);
    CHECK(c.project(goal, px, py));
    b.tap(c, px, py, 1.0f);
    for (int i = 0; i < 30 * 30; ++i) b.advance(1.0 / 30);
    CHECK((b.squadCentre(watch) - goal).length() < 6.0f);
    for (int i = 0; i < 120 * 30; ++i) b.advance(1.0 / 30);
    int remains = 0;
    for (const auto& r : b.world().remains()) remains += r.kind != illyria::sim::RemainKind::None;
    CHECK(remains > 0);
    CHECK(b.groundMarksAdded() > 0);
    CHECK(!b.takeDirtyRemains().empty() || remains > 0);
}

namespace {
void settle(Camera& c) {
    for (int i = 0; i < 300; ++i) c.advance(0.016f);
}
}  // namespace

TEST(camera_zoom_reaches_both_limits_and_banks_nothing_beyond_them) {
    Camera c = flatCamera();
    CHECK(Camera::kMinDistance <= 2.0f);
    for (int i = 0; i < 200; ++i) c.zoomAt(1.5f, 400, 300);
    settle(c);
    CHECK_NEAR(c.distance(), Camera::kMinDistance, 0.001);
    // 200 notches past the limit are not owed: one step out moves it at once.
    c.zoomAt(1.0f / 1.5f, 400, 300);
    settle(c);
    CHECK_NEAR(c.distance(), Camera::kMinDistance * 1.5f, 0.01);
    for (int i = 0; i < 200; ++i) c.zoomAt(1.0f / 1.5f, 400, 300);
    settle(c);
    CHECK_NEAR(c.distance(), c.maxDistance(), 0.5);
    c.zoomAt(1.5f, 400, 300);
    settle(c);
    CHECK_NEAR(c.distance(), c.maxDistance() / 1.5f, 0.5);
}

TEST(camera_zoom_holds_the_point_under_the_cursor) {
    Camera c = flatCamera();
    c.setBounds(-1e5f, -1e5f, 1e5f, 1e5f);
    for (const float start : {400.0f, 40.0f, 8.0f}) {
        c.lookAt(512, 512, start);
        c.rotate(0.7f);
        V3 before, after;
        CHECK(c.pickGround(650, 420, before));
        for (int i = 0; i < 6; ++i) c.zoomAt(1.2f, 650, 420);  // wheel notches in a row
        for (int i = 0; i < 30; ++i) c.advance(0.016f);
        CHECK(c.distance() < start);
        CHECK(c.pickGround(650, 420, after));
        CHECK_NEAR(after.x, before.x, 0.02 * start / 40 + 0.02);
        CHECK_NEAR(after.y, before.y, 0.02 * start / 40 + 0.02);
        for (int i = 0; i < 6; ++i) c.zoomAt(1.0f / 1.2f, 650, 420);
        settle(c);
        CHECK(c.pickGround(650, 420, after));
        CHECK_NEAR(after.x, before.x, 0.02 * start / 40 + 0.02);
        CHECK_NEAR(after.y, before.y, 0.02 * start / 40 + 0.02);
    }
}

// From high above, crossing mountains does not bob the view: the eye is lifted only where it would meet the ground.
TEST(a_camera_high_above_mountains_does_not_shake_and_one_near_the_ground_still_follows_it) {
    const auto peaks = [](float x, float y) { return 250.0f + 150.0f * std::sin(x * 0.006f) * std::cos(y * 0.008f) + 6.0f * std::sin(x * 0.2f + y * 0.15f); };
    Camera c = flatCamera();
    c.setHeightFn(peaks);
    c.lookAt(300, 300, 1500);
    settle(c);
    float prev = c.eye().z, prevStep = 0, worstJerk = 0, lowest = 1e9f;
    for (int i = 0; i < 240; ++i) {  // 4 s at 60 fps, panning over the peaks at the key pace
        c.pan(0.0f, 1500.0f * 0.9f / 60.0f);
        c.advance(1.0f / 60.0f);
        const V3 e = c.eye();
        const float step = e.z - prev;
        if (i > 0) worstJerk = std::max(worstJerk, std::abs(step - prevStep));  // how abruptly its rise changes
        prevStep = step;
        prev = e.z;
        lowest = std::min(lowest, e.z - peaks(e.x, e.y));
        CHECK(e.z >= peaks(e.x, e.y) + 0.3f);
    }
    // The ground has ridges and 6 m bumps; the eye's rise does not jerk with them.
    std::printf("  worst eye jerk %.3f m a frame a frame\n", worstJerk);
    CHECK(worstJerk < 2.0f);  // (15 m without the slow follow, 0.8 with it)
    CHECK(lowest > 0.3f);
    // Close in it is the ground's own height, exactly.
    c.lookAt(300, 300, 40);
    settle(c);
    for (int i = 0; i < 60; ++i) {
        c.pan(0.3f, 0.3f);
        c.advance(1.0f / 60.0f);
        CHECK_NEAR(c.target().z, peaks(c.target().x, c.target().y), 0.01);
    }
}

TEST(the_eye_is_never_left_inside_a_soldier) {
    Camera cam;
    cam.setViewport(1200, 800);
    cam.lookAt(100, 100, Camera::kMinDistance);
    const V3 bare = cam.eye();
    // A man where the eye is, one looked at, and one far off.
    const std::vector<Camera::Body> men = {{{bare.x + 0.1f, bare.y, 0}, 0.4f, 1.8f}, {{100, 100, 0}, 0.4f, 1.8f}, {{140, 100, 0}, 0.4f, 1.8f}};
    for (int i = 0; i < 120; ++i) cam.keepClear(men, 1 / 60.0f);
    const V3 e = cam.eye();
    for (const Camera::Body& b : men) CHECK(std::hypot(e.x - b.foot.x, e.y - b.foot.y) > b.radius + 0.3f);
    CHECK((e - bare).length() < 1.5f);
    // He walks on: the eye goes back to its place.
    for (int i = 0; i < 240; ++i) cam.keepClear({}, 1 / 60.0f);
    CHECK((cam.eye() - bare).length() < 0.01f);
}

TEST(camera_never_goes_below_the_terrain_at_the_closest_zoom) {
    Camera c = flatCamera();
    const auto hills = [](float x, float y) { return 3.0f + 2.0f * std::sin(x * 0.4f) + 2.0f * std::cos(y * 0.5f); };
    c.setHeightFn(hills);
    for (float yaw = 0; yaw < 6.3f; yaw += 0.9f) {
        c.lookAt(512, 512, 200);
        c.rotate(yaw - c.yaw());
        for (int i = 0; i < 100; ++i) c.zoomAt(1.5f, 400, 300);
        settle(c);
        CHECK_NEAR(c.distance(), Camera::kMinDistance, 0.001);
        for (float step = 0; step < 20; step += 0.7f) {
            c.pan(0.7f, 0.7f);
            const V3 e = c.eye();
            CHECK(e.z >= hills(e.x, e.y) + 0.3f);
        }
    }
}

namespace {
}  // namespace

// A mouse's right button, with men selected (the hold handler accepts): pressed and moved at once it turns the view; held
// still a moment it is the order's facing line. The frame's update and the pointer's events share one clock (the
// desktop once gave them two, and every right press was a hold on the next frame).
TEST(gestures_right_drag_turns_the_view_even_with_men_selected_and_a_held_press_is_a_facing) {
    Camera c = flatCamera();
    Gestures g(c, [](float, float) {});
    int holds = 0;
    g.setMouse(true);
    g.setHold([&](float, float, bool) { ++holds; return true; }, [](float, float) {}, [](float, float, bool) {});
    const double t0 = 100000.0;  // (a late clock: the press's own time, not the start of the program)
    const float yaw0 = c.yaw();
    g.pointer(PointerEvent::Down, 1, 400, 300, 2, t0);
    g.update(t0 + 16);  // a frame between the press and the first move
    g.pointer(PointerEvent::Move, 1, 440, 300, 2, t0 + 40);
    g.update(t0 + 50);
    g.pointer(PointerEvent::Move, 1, 520, 300, 2, t0 + 80);
    g.pointer(PointerEvent::Up, 1, 520, 300, 2, t0 + 120);
    CHECK(holds == 0);
    CHECK(std::abs(c.yaw() - yaw0) > 0.3f);

    const float yaw1 = c.yaw();
    const double t1 = t0 + 1000;
    g.pointer(PointerEvent::Down, 1, 400, 300, 2, t1);
    for (double t = t1 + 16; t < t1 + 400; t += 16) g.update(t);  // held still
    CHECK(holds == 1);
    g.pointer(PointerEvent::Move, 1, 520, 300, 2, t1 + 420);
    g.pointer(PointerEvent::Up, 1, 520, 300, 2, t1 + 450);
    CHECK_NEAR(c.yaw(), yaw1, 1e-6);
}

// A right click given on the move is still the order, where the button went down; a longer or a slower one is a drag.
TEST(gestures_a_quick_right_click_on_the_move_is_still_an_order) {
    Camera c = flatCamera();
    int orders = 0;
    float at = 0;
    Gestures g(c, [](float, float) {});
    g.setMouse(true);
    g.setSecondaryTap([&](float x, float) { ++orders, at = x; });
    const auto swipe = [&](double from, float px, double ms) {
        g.pointer(PointerEvent::Down, 1, 400, 300, 2, from);
        g.pointer(PointerEvent::Move, 1, 400 + px, 300, 2, from + ms / 2);
        g.pointer(PointerEvent::Up, 1, 400 + px, 300, 2, from + ms);
    };
    const float yaw = c.yaw();
    swipe(1000, 30, 90);
    CHECK(orders == 1);
    CHECK_NEAR(at, 400, 1e-6);
    CHECK_NEAR(c.yaw(), yaw, 1e-6);
    swipe(3000, 90, 90);
    CHECK(orders == 1);
    CHECK(std::abs(c.yaw() - yaw) > 0.1f);
}

// Men raised in the world by themselves are of no squad; the battle has a place for each at once, and the mouse may be over them.
TEST(men_of_no_squad_may_be_looked_at_as_soon_as_they_are_raised) {
    namespace sim = illyria::sim;
    Battle b(3);
    sim::World& w = b.mutableWorld();
    const V3 at = b.zoneCentre();
    std::vector<sim::EntityId> men;
    for (int i = 0; i < 40; ++i)
        men.push_back(w.spawnUnit(0, {sim::Fixed::fromInt(static_cast<int>(at.x) + i % 8 * 2), sim::Fixed::fromInt(static_cast<int>(at.y) + i / 8 * 2), sim::Fixed::zero()},
                                  {sim::Fixed::one(), sim::Fixed::zero(), sim::Fixed::zero()}, sim::unitStats(sim::UnitType::Warrior)));
    b.takeIn();
    for (const sim::EntityId id : men) CHECK(b.squadOf(id) == -1 && !b.unitMoving(id - 1) && (b.unitPosition(id - 1) - at).length() < 200);
}
