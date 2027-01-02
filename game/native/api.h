#pragma once

// The game's C functions (game/app/app.cpp, ILLYRIA_API) as the HUD and the input call them, on the desktop and in the
// browser: input, the HUD's state, starting a mode. Only the ones they use.

#include <cstdint>

extern "C" {
const char* illyria_version();
int illyria_start_mode(const char* id, const char* options);
const char* illyria_mode_error();
const char* illyria_skirmish_offers();
const char* illyria_skirmish_buy(int budget, int engines);
const char* illyria_march_state();  // the March's book (march.h): {} with none
const char* illyria_march_stages();       // its battles' names, in order
void illyria_test_finale();
int illyria_march_supplies(int stage);    // 1: recruits and stores are had after that battle
int illyria_menu_view(int kind, int n);  // the land behind a page of the menu: 1 the Long Walk's road, n battles won; 2 a place to hold; 0 none
const char* illyria_road();              // that road on the screen
const char* illyria_horde_ground(int place, int difficulty, int holders, int waves);  // that hill on the screen, and what comes at it
int illyria_march_load(const char* save);
const char* illyria_march_save();
int illyria_march_reinforce(int squad);
int illyria_march_resupply(int squad);  // a squad's satchels and missiles made up, nothing else (a train's stones; 1: done)
int illyria_march_fire(int squad);  // the fire option in camp: given to the squad, or its spent stores made up (1: done)
int illyria_march_retry();
void illyria_march_end();
const char* illyria_mode_hud();    // a match's own state ("{}" with none); the Tactics Lab's: mode_lab.h
const char* illyria_lab_drills();  // the Tactics Lab's list
void illyria_sandbox_fight(int side, int on);
void illyria_sandbox_dark(int side);
int illyria_sandbox_cast(const char* what, float x, float y);
int illyria_sandbox_spawn(int type, int side, int count, float x, float y);
void illyria_sandbox_side(int side);
void illyria_sandbox_slow(float share);
const char* illyria_sandbox_types();
void illyria_roll_show(int type, int count);  // the Muster Roll (hud_roll.cpp)
const char* illyria_roll_state();
int illyria_waiting();
const char* illyria_landing();
void illyria_landing_end();
void illyria_roll_fetch(int type);
void illyria_roll_play(const char* clip);
void illyria_roll_kill(int way);
void illyria_roll_view(float round, float pitch, float up, float distance);
const char* illyria_arenas();
const char* illyria_mode_places();  // the grounds a match can be fought on: [{"i","name","kind","recommended"}]
void illyria_mode_act(int kind, int option);  // Horde, between waves: 0 a squad of those offered, 1 ready, 2 the fallen hero back
const char* illyria_koth_sites();  // King of the Hill's sites (mode_koth.h)
const char* illyria_perf();
double illyria_sim_ms_per_tick();  // the last half second's simulation time a tick (its computer players included)
const char* illyria_version_label();  // "v0.1.42", or "dev build" for a build not given a version
const char* illyria_draw_counts();
void illyria_hide_parts(unsigned mask);
void illyria_set_graphics(int features, double maxPixelRatio);
void illyria_set_dynamic_resolution(int on);
int illyria_graphics_preset(int level);

void illyria_pointer(int type, int id, float x, float y, int button, double timeMs);
void illyria_wheel(float deltaY, float x, float y);
void illyria_pinch_wheel(float deltaY, float x, float y);
void illyria_scroll(float dx, float dy, float x, float y);
void illyria_pinch(float factor, float radians, float x, float y);
void illyria_camera_keys(int right, int forward, int turn, int zoom);
void illyria_camera_speed(float speed);
const char* illyria_camera_state();
const char* illyria_underwater_state();
void illyria_north_up();
void illyria_set_camera(float x, float y, float distance, float yaw);
void illyria_set_camera_world(float x, float y, float distance, float yaw);
void illyria_portrait(float x, float y, float distance, float round, float up, float pitch);
void illyria_set_camera_world(float x, float y, float distance, float yaw);
const char* illyria_mood(int mood);  // the sky (Renderer::setMood; -1: by place): says which it is
#ifdef ILLYRIA_DEV_HOOKS
void illyria_queue_demo();  // --queue-demo: see game/app/app.cpp
void illyria_paths_demo();  // --paths-demo: see game/app/app.cpp
void illyria_garrison_demo();  // --garrison-demo: see game/app/app.cpp
void illyria_set_shader_time(double seconds);  // --time-step: the renderer's clock (the water's animation) moved on by this much
const char* illyria_death_demo(int stage, float x, float y);  // --play's `deaths`: see game/app/app.cpp
int illyria_particles();  // --play's `stats`: the battle's particles alive
const char* illyria_tree_demo(float x, float y, float degrees, int list);  // --play's `deaths tree` and `deaths trees`: see game/app/app.cpp
const char* illyria_boulder_demo(int stage, float a, float b, float c, float d, int n, int own);  // --play's `boulder`: see game/app/app.cpp
const char* illyria_works_demo(const char* what, int side, int count, float x, float y, float tx, float ty, int garrison);  // --play's `works`: see game/app/app.cpp
const char* illyria_sandbox_place(int type, int side, int count, float dx, float dy);  // --play's `sandbox squad`: see game/app/app.cpp
int illyria_sandbox_cast_at(const char* what, float dx, float dy, float dirX, float dirY);
const char* illyria_army_spread();  // --play's `spread`: where the local side's men stand
#endif
void illyria_finish_detail();
void illyria_set_shift(int down);
void illyria_set_mouse(int mouse);
void illyria_set_keys(int force, int march);
void illyria_set_order_mode(int mode);
int illyria_order_mode();
int illyria_hover(float x, float y);

void illyria_select_squad(int index);
void illyria_toggle_squad(int index);
void illyria_focus_squad(int index);
void illyria_clear_selection();
void illyria_select_heroes();
void illyria_select_on_screen();
void illyria_select_all();  // every soldier the local side commands
int illyria_hot_spot();  // the camera to the fiercest fighting (1: there was some)
void illyria_focus_selection();
void illyria_set_formation(int f);
void illyria_scatter();
int illyria_group(int op, int slot);
int illyria_ungroup();
int illyria_split();
int illyria_cycle_group(int dir);
int illyria_plan(int op);
const char* illyria_formations();
void illyria_stop();
void illyria_hold();
int illyria_rally();
void illyria_rally_aim(int on);
int illyria_next_idle();
int illyria_answer_call();
const char* illyria_hover_words(float x, float y);
void illyria_gate(int release);
void illyria_special();
void illyria_detonate();
void illyria_hold_fire();
void illyria_guard();
void illyria_take();
void illyria_light();
void illyria_toggle_pause();
void illyria_cycle_speed();
void illyria_set_pace(float pace);
void illyria_restart();
void illyria_begin_battle();  // the deployment is done: the clock starts

const char* illyria_hud();
const char* illyria_labels();
const char* illyria_drag_box();

void illyria_conquest_pause();
void illyria_conquest_speed();
void illyria_conquest_select(unsigned id);
void illyria_conquest_open_city(int city);  // a tap on a town's marker or name: its army picked, its panel opened
void illyria_conquest_close_city();
void illyria_conquest_build(int trade, int branch);  // the building picked: made a workshop (branch 0), or a step along a branch
void illyria_conquest_unbuild();                     // ... taken back a fork
void illyria_conquest_produce(int city, int option);  // a town trains an option (-1: stops)
void illyria_conquest_produce_fire(int city, int option, int on);  // ... with the fire option (0: plain again)
void illyria_conquest_refit(int stack, int army);  // a squad in a town of ours: given the fire option, or its spent stores made up
void illyria_conquest_vector(int city, int choose);  // where a town sends its new armies (choose: tap a town next; else keep them home)
void illyria_conquest_build_boat(int city);
int illyria_conquest_search();       // the ruin, temple or sage the selected army stands on
int illyria_conquest_open_tomb();  // ... sends a man to open the tomb of the ruin it is at, its guard down
int illyria_conquest_bless(int town);
int illyria_conquest_bury();  // ... buries the dead of the old battlefield it stands by
int illyria_conquest_hire(int accept);  // the hero who offers his sword
void illyria_conquest_disband(int army);
void illyria_conquest_embark();
void illyria_conquest_land();
const char* illyria_conquest_state();
const char* illyria_conquest_save();
int illyria_conquest_saved_lord(const char* save);
void illyria_set_side_colour(const char* hex);
int illyria_minimap_kind();
void illyria_minimap_land();
const char* illyria_minimap();
const char* illyria_minimap_view();
void illyria_minimap_look(float x, float y);
void illyria_conquest_start(int hard);
}
