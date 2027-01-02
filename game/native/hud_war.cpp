// The Conquest's own things over the island: the news of the war, a hero who offers their sword, and what the armies
// selected can do where they stand (search a ruin, board a boat, land, go home).
#include <SDL3/SDL.h>

#include <algorithm>

#include "api.h"
#include "hud.h"
#include "hud_parts.h"
#include "illyria/game/words.h"
#include "keymap.h"

namespace illyria::native {

namespace ig = illyria::game;

void Hud::drawWar(Overlay& o, const Json& camp, float w, float h, float floor) {
    const auto under = [&](float x, float y, float bw, float bh) { return pointerX_ >= x && pointerX_ < x + bw && pointerY_ >= y && pointerY_ < y + bh; };
    // What the armies selected can do here: a row of buttons over the cards.
    // (An act with nothing to press is a line of words over the row.)
    struct Act {
        std::string label;
        int what;
        bool can;
        art::Pic pic = art::Pic::Search;
        std::string badge;
        bool on = false;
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
        if (!camp.find("tomb") || site->str("ruin") != "tomb") acts.push_back({label, kWarSearch, site->flag("can"), kind == "temple" ? art::Pic::Bless : art::Pic::Search});
    }
    if (camp.find("tomb")) acts.push_back({"Open the tomb of " + camp.str("tomb"), kWarTomb, true, art::Pic::Tomb});
    if (const Json* dead = camp.find("dead")) {
        const int picked = static_cast<int>(dead->num("picked")), able = static_cast<int>(dead->num("able")), here = static_cast<int>(dead->num("here")), left = static_cast<int>(dead->num("left")), heads = static_cast<int>(dead->num("heads"));
        const auto them = [&](int n) { return n == 1 ? std::string(heads == 1 && picked == 1 ? "this man's head" : "this body") : heads == picked ? "these " + std::to_string(n) + " heads" : "these " + std::to_string(n) + " dead"; };
        if (left) acts.push_back({"Digging graves: " + std::to_string(left) + " left", 0, false});
        if (picked && !dead->flag("stack")) acts.push_back({"Select soldiers to bury " + them(picked), 0, false});
        else if (picked && !able) acts.push_back({"Too far off to bury " + them(picked), 0, false});
        else if (picked) acts.push_back({"Bury " + them(able), kWarBury, true, art::Pic::Bury, able > 1 ? std::to_string(able) : ""});
        else if (here) acts.push_back({here == 1 ? "Pick out the body here" : "Pick out the " + std::to_string(here) + " dead here", kWarBury, true, art::Pic::Bury});
    }
    if (camp.flag("canBanner")) {
        const bool now = illyria_order_mode() == 9;
        if (now) actNotes_.push_back("Click the ground for the banner");
        acts.push_back({now ? "Click the ground for the banner" : "Raise a banner: " + std::to_string(static_cast<int>(camp.num("bannerPrice"))) + " gold", kWarBanner, camp.num("gold") >= camp.num("bannerPrice"), art::Pic::Banner, std::to_string(static_cast<int>(camp.num("bannerPrice"))), now});
    }
    if (const Json* bless = camp.find("bless"); bless && bless->flag("chosen") && bless->num("share") == 0) acts.push_back({"Bless " + bless->str("name"), kWarBless, true, art::Pic::Bless});
    if (const Json* ship = camp.find("aboard")) {
        acts.push_back({"Aboard the " + ship->str("name") + ", " + std::to_string(static_cast<int>(ship->num("count"))) + " of " + std::to_string(static_cast<int>(ship->num("cap"))) + (ship->flag("canLand") ? ": land" : ""), kWarBoat, ship->flag("canLand"), art::Pic::Boat, std::to_string(static_cast<int>(ship->num("count"))) + "/" + std::to_string(static_cast<int>(ship->num("cap")))});
    } else if (const Json* boat = camp.find("embark")) {
        acts.push_back({"Board the " + boat->str("name") + " (" + ig::count(static_cast<int>(boat->num("cap")), "army", "armies") + ")", kWarBoat, true, art::Pic::Boat});
    }
    if (const std::vector<Json>& armies = camp.list("armies"); !armies.empty()) {
        std::string ids;
        bool rare = false, old = false;
        for (const Json& a : armies) ids += std::to_string(static_cast<int>(a.num("id"))) + ",", rare = rare || a.flag("rare"), old = old || a.num("rank") >= 2;
        const std::string name = armies.size() == 1 ? armies.front().str("name") : std::to_string(armies.size()) + " armies";
        const bool asked = disband_ == ids && SDL_GetTicks() - disbandMs_ < 3000;
        if (asked) actNotes_.push_back("Disband " + name + "? Press again" + (rare ? " (rare: never replaced)" : old ? " (veterans: never replaced)" : ""));
        acts.push_back({asked ? "Disband " + name + "? Press again" + (rare ? " (rare: never replaced)" : old ? " (veterans: never replaced)" : "") : "Disband " + name, kWarDisband, true, art::Pic::Disband, "", asked});
    }
    for (const Act& a : acts) {
        if (!a.can && a.what != kWarBanner) {
            actNotes_.push_back(a.label);
            continue;
        }
        const bool here = a.what != kWarBanner && a.what != kWarDisband && !hereHit_;
        if (here) hereHit_ = a.what;
        act(o, a.pic, a.what == kWarBanner ? keyNow(SDL_SCANCODE_LEFTBRACKET) : here ? "Enter" : "", a.label, a.what, a.can, a.on, a.badge);
    }

    // Over a banner half raised: how long it wants yet, at the hands that are on it.
    for (const Json& p : camp.list("poles")) {
        const int hands = static_cast<int>(p.num("hands"));
        const std::string line = hands == 0 ? (p.num("share") > 0 ? "Banner half raised: send men" : "Our banner goes up here") : "Raising our banner: " + std::to_string(hands) + (hands == 1 ? " man, " : " men, ") + std::to_string(static_cast<int>(p.num("left"))) + " s";
        const float bw = o.width(line, 13) + 28, bx = static_cast<float>(p.num("x")) - bw / 2, by = static_cast<float>(p.num("y")) - 40;
        if (by < 44 || by > floor - 160 || bx < 4 || bx + bw > w - 4) continue;
        ui::board(o, bx, by, bw, 36);
        o.text(bx + 14, by + 7, line, kInk, 13);
        ui::strength(o, bx + 14, by + 24, bw - 28, 5, 1, 1, static_cast<float>(p.num("share")) / 100.0f, kGold);
    }

    // Over the well of a town of his that is still frozen: what to do about it, or how far it is along.
    if (const Json* bless = camp.find("bless"); bless && bless->flag("on") && !camp.find("tree")) {
        const int share = static_cast<int>(bless->num("share"));
        const std::string name = bless->str("name");
        const std::string head = share > 0 ? "Blessing " + name + ": " + std::to_string(static_cast<int>(bless->num("left"))) + " s" : bless->flag("any") ? "Bless " + name : name + " is frozen";
        const std::string foot = share > 0 ? "Keep still, and keep foes away" : bless->flag("any") ? "Sends your priest or hero to the well" : "Bring a priest or a hero to this well";
        const float bw = std::max(o.width(head, 15), o.width(foot, 12)) + 32, bh = share > 0 ? 58.0f : 48.0f;
        const float bx = std::clamp(static_cast<float>(bless->num("x")) - bw / 2, 8.0f, std::max(8.0f, w - bw - 8)), by = static_cast<float>(bless->num("y")) - bh;
        const bool behind = camp.find("city") != nullptr && bx < 490;  // (under the open town's sheet)
        if (by > 44 && by + bh < floor - 130 && !behind) {
            const bool can = share == 0 && bless->flag("any"), lit = can && under(bx, by, bw, bh);
            ui::board(o, bx, by, bw, bh, lit);
            o.text(bx + (bw - o.width(head, 15)) / 2, by + 8, head, can || share > 0 ? kGold : kInk, 15);
            o.text(bx + (bw - o.width(foot, 12)) / 2, by + 26, foot, kInk, 12);
            if (share > 0) ui::strength(o, bx + 14, by + 44, bw - 28, 6, 1, 1, static_cast<float>(share) / 100.0f, kGold);
            if (can) hits_.push_back({bx, by, bw, bh, kWarBless});
        }
    }

    // A hero for hire: the offer stands until dawn.
    if (const Json* offer = camp.find("offer")) {
        constexpr float pw = 470, kPad = 28;
        const int price = static_cast<int>(offer->num("price"));
        const bool dear = camp.num("gold") < price;
        const std::string more = offer->str("companion");
        const int level = static_cast<int>(offer->num("level"));
        const std::string past = level > 2 ? ", a veteran of many fights (level 3)," : level > 1 ? ", who has led men before (level 2)," : "";
        const std::string band = more.empty() ? "" : (offer->num("squads") > 1 ? " Two squads come with them (" : " A squad comes with them (") + more + ") and ask no pay.";
        const std::vector<std::string> lines = wrap(o, offer->str("name") + past + " waits at " + offer->str("city") + " and will serve you for " + std::to_string(price) + " gold, paid now." +
                                                           band + " The offer stands until dawn.", 14, pw - 2 * kPad);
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

bool Hud::actHere() {
    if (!hereHit_ || menu_) return false;
    warClick(hereHit_);
    return true;
}
void Hud::bannerKey() {
    const Json camp = read(illyria_conquest_state());
    if (camp.flag("canBanner") && camp.num("gold") >= camp.num("bannerPrice")) warClick(kWarBanner);
}

void Hud::warClick(int what) {
    const Json camp = read(illyria_conquest_state());
    if (what == kWarSearch) {
        illyria_conquest_search();
    } else if (what == kWarTomb) {
        if (illyria_conquest_open_tomb()) say("Open it, and stand back from the door");
    } else if (what == kWarBanner) {
        illyria_set_order_mode(illyria_order_mode() == 9 ? 0 : 9);
    } else if (what == kWarBless) {
        if (const Json* bless = camp.find("bless")) illyria_conquest_bless(static_cast<int>(bless->num("town")));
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
