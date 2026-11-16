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

TEST(camera_pitch_goes_from_horizon_to_top_down) {
    Camera c = flatCamera();
    c.lookAt(512, 512, Camera::kMinDistance);
    const float near = c.pitch();
    c.lookAt(512, 512, Camera::kMaxDistance);
    CHECK(near < 0.4f);
    CHECK(c.pitch() > 1.2f);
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
    // Every unit type in the game is on the field (but the retired legion and, while they are out, the fliers:
    // units.h unitAvailable; their places are the ground stand-ins').
    std::vector<bool> seen(illyria::sim::kUnitTypeCount, false);
    for (const Squad& s : b.squads()) seen[static_cast<int>(s.type)] = true;
    for (int t = 0; t < illyria::sim::kUnitTypeCount; ++t) CHECK(seen[static_cast<size_t>(t)] == illyria::sim::unitAvailable(static_cast<illyria::sim::UnitType>(t)));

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

TEST(camera_settle_ends_the_glide_where_the_glide_was_going) {
    // What a press does: the ground under the pointer is the ground the view will rest on, not one it is gliding past.
    Camera glided = flatCamera(), snapped = flatCamera();
    for (Camera* c : {&glided, &snapped}) {
        c->lookAt(512, 512, 300);
        c->zoomAt(3.0f, 200, 150);
        c->advance(0.016f);
    }
    CHECK(snapped.distance() > 150.0f);  // still gliding
    snapped.settle();
    settle(glided);
    CHECK_NEAR(snapped.distance(), glided.distance(), 0.5);
    V3 a, b;
    CHECK(snapped.pickGround(200, 150, a) && glided.pickGround(200, 150, b));
    CHECK_NEAR(a.x, b.x, 1.0);
    CHECK_NEAR(a.y, b.y, 1.0);
    // And it holds: nothing more is owed.
    const float d = snapped.distance();
    snapped.advance(0.5f);
    CHECK_NEAR(snapped.distance(), d, 0.001);
}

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

TEST(camera_wheel_steps_are_equal_in_log_distance_at_every_distance_and_input) {
    for (const float start : {10.0f, 100.0f, 1000.0f}) {
        Camera c = flatCamera();
        c.setBounds(-1e5f, -1e5f, 1e5f, 1e5f);
        c.lookAt(512, 512, start);
        Gestures g(c, [](float, float) {});
        g.wheel(-100, 400, 300);  // a mouse notch in
        settle(c);
        CHECK_NEAR(std::log(start / c.distance()), 0.15, 1e-3);
        // Many small trackpad-sized deltas that add up to a notch are the same step.
        c.lookAt(512, 512, start);
        for (int i = 0; i < 25; ++i) g.wheel(-4, 400, 300);
        settle(c);
        CHECK_NEAR(std::log(start / c.distance()), 0.15, 1e-3);
        // A browser pinch (ctrl-wheel) and a pinch's scale are one zoom.
        c.lookAt(512, 512, start);
        g.pinchWheel(-10, 400, 300);
        settle(c);
        const float viaWheel = c.distance();
        c.lookAt(512, 512, start);
        g.pinch(std::exp(0.1f), 0, 400, 300);
        settle(c);
        CHECK_NEAR(c.distance(), viaWheel, 1e-3 * start);
    }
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

// A shore: the bed under water is metres below the land beside it. Crossing it near the ground must not bump the view.
TEST(a_camera_crossing_a_shore_near_the_ground_eases_over_the_step_and_does_not_bump) {
    // Land at 3 m for x > 520, the bed at -12 m for x < 518, a steep bank between.
    const auto shore = [](float x, float) { return x > 520.0f ? 3.0f : x < 518.0f ? -12.0f : -12.0f + (x - 518.0f) * 7.5f; };
    Camera c = flatCamera();
    c.setHeightFn(shore);
    c.lookAt(540, 300, 60);
    settle(c);
    float prev = c.eye().z, worstStep = 0, lowest = 1e9f, highest = -1e9f;
    for (int i = 0; i < 240; ++i) {  // 4 s: from the land, over the bank, out over the bed and back
        const float dir = i < 120 ? -1.0f : 1.0f;
        c.pan(0.0f, dir * 0.6f);  // 36 m/s across the bank (the view looks along +x)
        c.advance(1.0f / 60.0f);
        const V3 e = c.eye();
        worstStep = std::max(worstStep, std::abs(e.z - prev));
        prev = e.z;
        lowest = std::min(lowest, c.target().x);
        highest = std::max(highest, c.target().x);
        CHECK(e.z >= shore(e.x, e.y) + 0.3f);
    }
    CHECK(lowest < 515.0f && highest > 524.0f);  // it did cross the bank
    std::printf("  worst eye step over the shore %.3f m a frame\n", worstStep);
    CHECK(worstStep < 1.0f);  // the 15 m step is eased over about a second (it was a 15 m jump in one frame)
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
// Wheel notches at a pointer, the glide run to its end: how far (in pixels) the ground that was under the pointer has
// slid from it. (In pixels, not metres: a ray that skims the hills moves its hit by hundreds of metres for a pixel.)
float zoomDrift(Camera c, int notches, float px, float py, bool wheelEachFrame) {
    V3 before;
    CHECK(c.pickGround(px, py, before));
    Gestures g(c, [](float, float) {});
    for (int n = 0; n < notches; ++n) {
        g.wheel(-100.0f, px, py);
        for (int f = 0; f < (wheelEachFrame ? 2 : 40); ++f) c.advance(1.0f / 60);
    }
    for (int f = 0; f < 240; ++f) c.advance(1.0f / 60);
    float qx = 0, qy = 0;
    if (!c.project(before, qx, qy)) return 1e6f;
    return std::hypot(qx - px, qy - py);
}
}  // namespace

TEST(camera_wheel_zoom_holds_the_ground_under_the_pointer) {
    // Flat land and rolling land, from a close tilted view to the whole island, off-centre pointers, a turned view.
    const std::pair<float, float> pointers[] = {{600, 200}, {150, 480}, {400, 300}, {700, 560}};
    for (const bool hilly : {false, true}) {
        for (const float distance : {12.0f, 40.0f, 120.0f, 400.0f, 1500.0f, 4000.0f}) {
            for (const float yaw : {0.0f, 1.1f}) {
                for (const bool rested : {true, false}) {
                    for (const auto& p : pointers) {
                        Camera c;
                        c.setBounds(0, 0, 8000, 8000);
                        c.setViewport(800, 600);
                        c.setHeightFn([hilly](float x, float y) { return hilly ? 25.0f * std::sin(x * 0.01f) + 15.0f * std::cos(y * 0.013f) + 40.0f : 0.0f; });
                        c.lookAt(4000, 4000, distance);
                        c.rotate(yaw);
                        for (int f = 0; f < 120; ++f) c.advance(1.0f / 60);  // (the view's centre settled on its ground)
                        const float drift = zoomDrift(c, 3, p.first, p.second, !rested);
                        if (!(drift < 3.0f))
                            std::printf("  distance %.0f yaw %.1f hilly %d %s pointer (%.0f,%.0f): the ground slid %.1f px\n", distance, yaw, hilly, rested ? "rested" : "per frame",
                                        p.first, p.second, drift);
                        CHECK(drift < 3.0f);
                    }
                }
            }
        }
    }
}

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
