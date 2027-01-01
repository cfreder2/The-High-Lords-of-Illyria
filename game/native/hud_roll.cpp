// The Muster Roll: every kind of soldier and beast in the game, close up on a bare field (SandboxOptions::bare), and all that he
// can do: how he stands about, how he goes and fights, and the ways he dies. Left and right are the kinds, up and down what he
// does; a drag turns him round, the wheel comes nearer. The engine's side of it: illyria_roll_show and the rest (game/app/app.cpp).

#include <algorithm>
#include <string>

#include "api.h"
#include "audio.h"
#include "hud.h"
#include "hud_parts.h"

namespace illyria::native {

namespace {

constexpr int kRlAct = 0, kRlLess = 100, kRlMore = 101, kRlMen = 102, kRlPace = 103, kRlMenu = 104, kRlDark = 105;  // presses: + what he does
constexpr float kPaces[] = {1.0f, 0.4f, 0.15f};
constexpr const char* kPaceName[] = {"Full speed", "Slow", "Slowest"};
constexpr int kRank = 6;

struct Act {
    const char* clip;
    const char* name;
};
constexpr Act kMoves[] = {{"walk", "Walk"}, {"run", "Run"}, {"sprint", "Sprint"}, {"fly", "Fly"}, {"attack", "Attack"}, {"throw", "Throw"}, {"block", "Block"}, {"flinch", "Struck"}, {"celebrate", "Celebrate"}};
// (strikeDead's ways, game/app/app.cpp)
constexpr Act kPartings[] = {{"!8", "Mount killed"}, {"!9", "Rider killed"}};  // (a rider's)
constexpr Act kDeaths[] = {{"!5", "Shot"}, {"!4", "Cut down"}, {"!2", "Clubbed"}, {"!3", "Burned"}, {"!1", "Blown up"}};

}  // namespace

void Hud::rollBegin() {
    start("sandbox", "{\"place\":4,\"bare\":1}");
    rollOn_ = rollStale_ = true;
    rollAct_ = rollPace_ = 0;
    rollNear_ = 1;
    rollDark_ = false;
}

bool Hud::rollOpen() const { return rollOn_ && playing_ && !menu_ && busyFrames_ == 0; }

std::vector<std::pair<std::string, std::string>> Hud::rollActs() const {
    std::vector<std::pair<std::string, std::string>> acts = {{"At ease", ""}};
    const auto has = [&](const std::string& c) { return std::find(rollClips_.begin(), rollClips_.end(), c) != rollClips_.end(); };
    for (const Act& a : kMoves)
        if (has(a.clip)) acts.push_back({a.name, a.clip});
    if (has("idle")) acts.push_back({"On his guard", "idle"});
    for (int k = 1; k <= 9; ++k)
        if (has("stand" + std::to_string(k))) acts.push_back({"Stance " + std::to_string(k), "stand" + std::to_string(k)});
    for (int k = 1; k <= 9; ++k)
        if (has("fidget" + std::to_string(k))) acts.push_back({"Habit " + std::to_string(k), "fidget" + std::to_string(k)});
    for (const Act& a : kPartings)
        if (rollRides_) acts.push_back({a.name, a.clip});
    for (const Act& a : kDeaths) acts.push_back({a.name, a.clip});
    return acts;
}

// The kind `by` further on, doing what the last one did if he can.
void Hud::rollShow(int by) {
    const int n = static_cast<int>(rollTypes_.size());
    if (n == 0) return;
    const std::string was = rollActs()[static_cast<size_t>(rollAct_)].second;
    rollAt_ = ((rollAt_ + by) % n + n) % n;
    illyria_roll_show(rollTypes_[static_cast<size_t>(rollAt_)].first, rollCount_);
    rollDead_ = false;
    rollClips_.clear();
    const Json st = read(illyria_roll_state());
    for (const Json& c : st.list("clips")) rollClips_.push_back(c.string);
    rollRides_ = st.flag("rides");
    const auto acts = rollActs();
    rollAct_ = 0;
    for (size_t i = 0; i < acts.size(); ++i)
        if (acts[i].second == was && was.rfind('!', 0) != 0) rollAct_ = static_cast<int>(i);
    illyria_roll_play(acts[static_cast<size_t>(rollAct_)].second.c_str());
    for (const int k : {1, n - 1, 2}) illyria_roll_fetch(rollTypes_[static_cast<size_t>((rollAt_ + k) % n)].first);  // (those he may turn to next)
}

void Hud::rollDo(int act) {
    const auto acts = rollActs();
    const int n = static_cast<int>(acts.size());
    act = ((act % n) + n) % n;
    if (rollDead_) rollShow(0);
    rollAct_ = act;
    const std::string& clip = acts[static_cast<size_t>(act)].second;
    if (clip.rfind('!', 0) == 0) illyria_roll_kill(std::atoi(clip.c_str() + 1)), rollDead_ = true;
    else illyria_roll_play(clip.c_str());
}

void Hud::rollMen() {
    rollCount_ = rollCount_ == 1 ? kRank : 1;
    rollShow(0);
}

void Hud::rollPace() {
    rollPace_ = (rollPace_ + 1) % 3;
    illyria_sandbox_slow(kPaces[rollPace_]);
}

void Hud::rollKey(Key k) {
    switch (k) {
        case Key::Left: rollShow(-1); break;
        case Key::Right: rollShow(1); break;
        case Key::Up: rollDo(rollAct_ - 1); break;
        case Key::Down: rollDo(rollAct_ + 1); break;
        case Key::Enter: rollDo(rollAct_); break;
        case Key::Back: openMenu(); break;
    }
}

void Hud::rollClick(int what) {
    if (what == kRlLess) rollShow(-1);
    else if (what == kRlMore) rollShow(1);
    else if (what == kRlMen) rollMen();
    else if (what == kRlPace) rollPace();
    else if (what == kRlDark) rollDark_ = !rollDark_, illyria_sandbox_dark(rollDark_ ? 0 : -1);
    else if (what == kRlMenu) openMenu();
    else if (what >= kRlAct && what < kRlLess) rollDo(what - kRlAct);
    rollX_ = rollY_ = -1;  // (a press on the page turns nobody)
}

bool Hud::rollPress(float x, float y) {
    rollX_ = x, rollY_ = y;
    return true;
}

bool Hud::rollTurn(float x, float y) {
    if (rollX_ < 0) return true;
    rollRound_ -= (x - rollX_) * 0.01f;
    rollPitch_ = std::clamp(rollPitch_ + (y - rollY_) * 0.006f, -0.05f, 1.3f);
    rollX_ = x, rollY_ = y;
    return true;
}

bool Hud::rollZoom(float notches) {
    rollNear_ = std::clamp(rollNear_ * std::pow(0.9f, notches), 0.25f, 4.0f);
    return true;
}

void Hud::drawRoll(Overlay& o, float w, float h) {
    sbOn_ = false;
    if (rollTypes_.empty()) {
        // ("": a kind not offered.)
        const Json all = read(illyria_sandbox_types());
        for (size_t i = 0; i < all.items.size(); ++i)
            if (!all.items[i].string.empty()) rollTypes_.push_back({static_cast<int>(i), all.items[i].string});
        if (rollTypes_.empty()) return;
    }
    if (rollStale_) {
        rollStale_ = false;
        rollCount_ = 1;
        illyria_mood(0);  // (a clear noon to see by)
        rollShow(0);
    }
    const Json st = read(illyria_roll_state());
    if (rollClips_.empty() && !rollDead_ && !st.list("clips").empty()) rollShow(0);  // (his model comes a moment after him)
    // Head to foot in the picture, whatever his size; nearer, his face more than his belt.
    const float tall = std::max(0.5f, static_cast<float>(st.num("height"))), wide = static_cast<float>(st.num("radius"));
    const float far = std::max(1.75f * tall, 5.0f * wide) + static_cast<float>(rollCount_ - 1) * std::max(1.6f, 2.6f * wide) * 0.95f;
    illyria_roll_view(rollRound_, rollPitch_, tall * (rollNear_ < 1 ? 0.52f + 0.36f * std::min(1.0f, (1 - rollNear_) / 0.6f) : 0.52f), far * rollNear_);
    if (hidden_) return drawSaid(o, w, h);

    const auto acts = rollActs();
    const auto split = std::find_if(acts.begin(), acts.end(), [](const auto& a) { return a.second.rfind('!', 0) == 0; }) - acts.begin();
    const float rows = static_cast<float>(acts.size()), px = 12, py = 12, pw = 230;
    const float row = std::clamp((h - 24 - 176) / (rows + 2), 13.0f, 20.0f), size = std::min(13.5f, row * 0.72f), ph = 144 + row * (rows + 1.2f) + 28;
    ui::plate(o, px, py, pw, ph);
    // Who.
    const std::string& name = rollTypes_[static_cast<size_t>(rollAt_)].second;
    float y = py + 12;
    ui::button(o, px + 8, y, 26, 26, "<", false, false, 15);
    ui::button(o, px + pw - 34, y, 26, 26, ">", false, false, 15);
    hits_.push_back({px + 4, y - 4, 36, 34, kRlLess});
    hits_.push_back({px + pw - 40, y - 4, 36, 34, kRlMore});
    const float ns = fit(o, name, 17, pw - 84);
    o.text(px + (pw - o.width(name, ns)) / 2, y + 4, name, kOrange, ns);
    y += 32;
    const std::string of = std::to_string(rollAt_ + 1) + " of " + std::to_string(rollTypes_.size());
    o.text(px + (pw - o.width(of, 11)) / 2, y, of, kDim, 11);
    y += 20;
    const float half = (pw - 22) / 2;
    ui::button(o, px + 8, y, half, 22, rollCount_ > 1 ? "Six of them" : "One man", false, false, 12);
    ui::button(o, px + 14 + half, y, half, 22, kPaceName[rollPace_], rollPace_ != 0, false, 12);
    hits_.push_back({px + 8, y, half, 22, kRlMen});
    hits_.push_back({px + 14 + half, y, half, 22, kRlPace});
    y += 26;
    ui::button(o, px + 8, y, pw - 16, 22, rollDark_ ? "Corrupted by the dark" : "His own self", rollDark_, false, 12);
    hits_.push_back({px + 8, y, pw - 16, 22, kRlDark});
    y += 34;
    // What he does.
    for (size_t i = 0; i < acts.size(); ++i) {
        if (static_cast<std::ptrdiff_t>(i) == split) o.text(px + 12, y + row * 0.15f, "HIS DEATH", kOrange, size * 0.85f), y += row * 1.2f;
        const bool on = static_cast<int>(i) == rollAct_;
        if (on) ui::chosen(o, px + 6, y, pw - 12, row);
        o.text(px + 14, y + (row - size) / 2 - 1, acts[i].first, on ? ui::kDark : kInk, size);
        hits_.push_back({px + 6, y, pw - 12, row, kRlAct + static_cast<int>(i)});
        y += row;
    }
    y += 6;
    ui::button(o, px + 8, y, pw - 16, 22, "Back to the menu", false, false, 12);
    hits_.push_back({px + 8, y, pw - 16, 22, kRlMenu});
    hits_.push_back({px, py, pw, ph, 199});  // (the page itself)
    const std::string help = "Left and right: who     Up and down: what     Drag: turn     Wheel: nearer     Tab: six     Enter: again     Esc: menu";
    const float hs = fit(o, help, 12, w - pw - 60), hw = o.width(help, hs) + 24, hx = px + pw + (w - px - pw - hw) / 2;
    ui::plate(o, hx, h - 34, hw, 24);
    o.text(hx + 12, h - 29, help, kDim, hs);
    if (paused()) o.text(hx + 12, 16, "Paused", kGold, 15);
    drawSaid(o, w, h);
}

}  // namespace illyria::native
