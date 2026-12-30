// The Conquest's own things over the island: the news of the war, a hero who offers their sword, and what the armies
// selected can do where they stand (search a ruin, board a boat, land, go home).
#include <SDL3/SDL.h>

#include <algorithm>

#include "api.h"
#include "hud.h"
#include "hud_parts.h"
#include "illyria/game/words.h"

namespace illyria::native {

namespace ig = illyria::game;

void Hud::drawWar(Overlay& o, const Json& camp, float w, float h, float floor) {
    const auto under = [&](float x, float y, float bw, float bh) { return pointerX_ >= x && pointerX_ < x + bw && pointerY_ >= y && pointerY_ < y + bh; };
    // The news, under the map (or at the top right without it): the newest first, until a press puts it away.
    std::string all;
    for (const Json& n : camp.list("news")) all += n.string + "|";
    if (!all.empty() && all != newsShown_) {
        constexpr float kWidth = 270;
        std::vector<std::pair<std::string, bool>> lines;
        for (const Json& n : camp.list("news"))
            for (const std::string& l : wrap(o, n.string, 12, kWidth - 34)) lines.push_back({l, &n == &camp.list("news").front()});
        const float x = w - kWidth - 10, y0 = miniH0_ > 0 ? miniY_ + miniH0_ + 18 : 44, nh = 12 + 16 * static_cast<float>(lines.size());
        if (y0 + nh < floor - 60) {
            ui::plate(o, x, y0, kWidth, nh);
            float y = y0 + 6;
            for (const auto& [line, newest] : lines) o.text(x + 8, y, line, newest ? kInk : kDim, 12), y += 16;
            const bool lit = under(x + kWidth - 22, y0, 22, 22);
            o.line(x + kWidth - 15, y0 + 8, x + kWidth - 8, y0 + 15, 1.6f, lit ? kOrange : kDim);
            o.line(x + kWidth - 8, y0 + 8, x + kWidth - 15, y0 + 15, 1.6f, lit ? kOrange : kDim);
            hits_.push_back({x + kWidth - 24, y0, 24, 24, kWarNews});
        }
    }

    // What the armies selected can do here: a row of buttons over the cards.
    struct Act {
        std::string label;
        int what;
        bool can;
    };
    std::vector<Act> acts;
    if (const Json* site = camp.find("site")) {
        const std::string kind = site->str("kind"), name = site->str("name");
        const std::string label = kind == "temple" ? (site->flag("can") ? "Visit " + name : "Blessed here already")
                                  : site->flag("searched") ? name + (kind == "ruin" ? " lies empty" : " has spoken")
                                  : site->str("ruin") == "guard" ? "The guard of " + name + " stands against us"
                                  : site->str("ruin") == "fight" ? "What was in the tomb is out: fight"
                                  : site->str("ruin") == "door" ? "The tomb is opening: stand back"
                                  : site->str("ruin") == "opening" ? "A man is on his way to open the tomb"
                                  : site->str("ruin") == "tomb" ? "The tomb of " + name + " is shut"
                                  : site->str("ruin") == "open" ? (site->flag("hero") ? "Claiming what " + name + " holds" : "Bring a hero to claim what " + name + " holds")
                                  : !site->flag("hero") ? "Only a hero can search here"
                                  : (kind == "ruin" ? "Search " : "Consult ") + name;
        if (!camp.find("tomb") || site->str("ruin") != "tomb") acts.push_back({label, kWarSearch, site->flag("can")});
    }
    if (camp.find("tomb")) acts.push_back({"Open the tomb of " + camp.str("tomb"), kWarTomb, true});
    if (const Json* dead = camp.find("dead")) {
        const int picked = static_cast<int>(dead->num("picked")), able = static_cast<int>(dead->num("able")), here = static_cast<int>(dead->num("here")), left = static_cast<int>(dead->num("left")), heads = static_cast<int>(dead->num("heads"));
        const auto them = [&](int n) { return n == 1 ? std::string(heads == 1 && picked == 1 ? "this man's head" : "this body") : heads == picked ? "these " + std::to_string(n) + " heads" : "these " + std::to_string(n) + " dead"; };
        if (left) acts.push_back({"Digging graves: " + std::to_string(left) + " left", 0, false});
        if (picked && !dead->flag("stack")) acts.push_back({"Select soldiers to bury " + them(picked), 0, false});
        else if (picked && !able) acts.push_back({"Too far off to bury " + them(picked), 0, false});
        else if (picked) acts.push_back({"Bury " + them(able), kWarBury, true});
        else if (here) acts.push_back({here == 1 ? "Pick out the body here" : "Pick out the " + std::to_string(here) + " dead here", kWarBury, true});
    }
    if (const Json* ship = camp.find("aboard")) {
        acts.push_back({"Aboard the " + ship->str("name") + ", " + std::to_string(static_cast<int>(ship->num("count"))) + " of " + std::to_string(static_cast<int>(ship->num("cap"))) + (ship->flag("canLand") ? ": land" : ""), kWarBoat, ship->flag("canLand")});
    } else if (const Json* boat = camp.find("embark")) {
        acts.push_back({"Board the " + boat->str("name") + " (" + ig::count(static_cast<int>(boat->num("cap")), "army", "armies") + ")", kWarBoat, true});
    }
    if (const std::vector<Json>& armies = camp.list("armies"); !armies.empty()) {
        std::string ids;
        bool rare = false, old = false;
        for (const Json& a : armies) ids += std::to_string(static_cast<int>(a.num("id"))) + ",", rare = rare || a.flag("rare"), old = old || a.num("rank") >= 2;
        const std::string name = armies.size() == 1 ? armies.front().str("name") : std::to_string(armies.size()) + " armies";
        const bool asked = disband_ == ids && SDL_GetTicks() - disbandMs_ < 3000;
        acts.push_back({asked ? "Disband " + name + "? Press again" + (rare ? " (rare: never replaced)" : old ? " (veterans: never replaced)" : "") : "Disband " + name, kWarDisband, true});
    }
    float x = 8;
    const float y = floor - 118;
    for (const Act& a : acts) {
        const float bw = o.width(a.label, 14) + 30;
        ui::button(o, x, y, bw, 26, a.label, a.can && under(x, y, bw, 26), !a.can, 14);
        if (a.can) hits_.push_back({x, y, bw, 26, a.what});
        x += bw + 10;
    }

    // A hero for hire: the offer stands until dawn.
    if (const Json* offer = camp.find("offer")) {
        constexpr float pw = 470, kPad = 28;
        const int price = static_cast<int>(offer->num("price"));
        const bool dear = camp.num("gold") < price;
        const std::string more = offer->str("companion");
        const std::vector<std::string> lines = wrap(o, offer->str("name") + " waits at " + offer->str("city") + " and will serve you for " + std::to_string(price) + " gold, paid now." +
                                                           (more.empty() ? "" : " " + more + " ride with them, and serve for nothing.") + " The offer stands until dawn.", 14, pw - 2 * kPad);
        const float ph = 62 + 20 * static_cast<float>(lines.size()) + 60, px = (w - pw) / 2, py = std::max(100.0f, h * 0.16f);
        ui::panel(o, px, py, pw, ph);
        o.title(px + kPad, py + 24, "A Sword for Hire", kOrange, 20);
        float ty = py + 58;
        for (const std::string& l : lines) o.text(px + kPad, ty, l, kInk, 14), ty += 20;
        const std::string hire = "Hire for " + std::to_string(price) + " gold";
        const float hw = 210, dw = 110, by = py + ph - 50, hx = px + pw - kPad - hw, dx = hx - 12 - dw;
        ui::button(o, hx, by, hw, 28, hire, under(hx, by, hw, 28), dear);
        ui::button(o, dx, by, dw, 28, "Decline", under(dx, by, dw, 28));
        std::vector<Rect> sheet;
        if (!dear) sheet.push_back({hx, by, hw, 28, kWarHire});
        sheet.push_back({dx, by, dw, 28, kWarDecline});
        sheet.push_back({px, py, pw, ph, kTownSwallow});
        hits_.insert(hits_.begin(), sheet.begin(), sheet.end());
    }
}

void Hud::warClick(int what) {
    const Json camp = read(illyria_conquest_state());
    if (what == kWarNews) {
        newsShown_.clear();
        for (const Json& n : camp.list("news")) newsShown_ += n.string + "|";
    } else if (what == kWarSearch) {
        illyria_conquest_search();
    } else if (what == kWarTomb) {
        if (illyria_conquest_open_tomb()) say("Open it, and stand back from the door");
    } else if (what == kWarBury) {
        illyria_conquest_bury();
    } else if (what == kWarBoat) {
        if (camp.find("aboard")) illyria_conquest_land();
        else illyria_conquest_embark();
    } else if (what == kWarHire) {
        const Json* offer = camp.find("offer");
        if (offer && illyria_conquest_hire(1)) say(offer->str("name") + " rides to your banner");
    } else if (what == kWarDecline) {
        illyria_conquest_hire(0);
    } else if (what == kWarDisband) {  // twice, to be sure: veterans and rare troops can never be replaced
        std::string ids;
        for (const Json& a : camp.list("armies")) ids += std::to_string(static_cast<int>(a.num("id"))) + ",";
        if (disband_ == ids && SDL_GetTicks() - disbandMs_ < 3000) {
            for (const Json& a : camp.list("armies")) illyria_conquest_disband(static_cast<int>(a.num("id")));
            say("Disbanded, and gone home");
            disband_.clear();
        } else {
            disband_ = ids, disbandMs_ = SDL_GetTicks();
        }
    }
}

}  // namespace illyria::native
