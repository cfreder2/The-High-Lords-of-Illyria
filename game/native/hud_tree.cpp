// The tree of a building picked in a town of his (docs/BUILDING_TREES.md), over its roof: what it is and whom it trains, above
// that the ways it can go, and above each the step beyond. What is taken is lit, what is closed is dark; a press builds.
#include <SDL3/SDL.h>

#include <algorithm>

#include "api.h"
#include "hud.h"
#include "hud_parts.h"
#include "illyria/game/words.h"

namespace illyria::native {

namespace {
using art::Pic;
constexpr float kTile = 50, kFace = 42, kStrip = 62, kRowTall = 88;
constexpr Pic kTradePic[] = {Pic::House, Pic::Keep, Pic::Swords, Pic::Bow, Pic::Shoe, Pic::Anvil, Pic::Wheel};
Pic stepPic(int trade, int branch) {
    static constexpr Pic kOf[][3] = {{Pic::House, Pic::House, Pic::House}, {Pic::Shield, Pic::Scales, Pic::Crown}, {Pic::Drum, Pic::Chevrons, Pic::Drum}, {Pic::FireArrow, Pic::Bow, Pic::Bow},
                                     {Pic::Fireball, Pic::Lance, Pic::Lance}, {Pic::Armour, Pic::Pikes, Pic::Pikes}, {Pic::Engine, Pic::Barrel, Pic::Barrel}};
    return branch ? kOf[trade][branch - 1] : kTradePic[trade];
}
}  // namespace

void Hud::drawTree(Overlay& o, const Json& camp, const Json& tree, float w, float h, float floor) {
    const int gold = static_cast<int>(camp.num("gold")), trade = static_cast<int>(tree.num("trade"));
    const std::vector<Json>&nodes = tree.list("nodes"), &trains = tree.list("trains");
    const bool house = trade == 0 || (nodes.size() == 1);
    const size_t columns = house ? nodes.size() : nodes.size() / 2;
    const float column = house ? 92.0f : 128.0f;
    const std::string name = tree.str("name");
    const int undo = static_cast<int>(tree.num("undo"));
    const float title = o.titleWidth(name, 17);
    const float stripW = 14 + 40 + 8 + title + 14 + static_cast<float>(trains.size()) * (kFace + 8) + (undo >= 0 ? 44.0f : 0.0f) + 6;
    const float wide = std::max(stripW, column * static_cast<float>(columns) + 12);
    const float tall = kStrip + kRowTall * (house ? 1 : 2) + 34;
    // Its foot over the roof, and all of it in the field.
    const float mid = std::clamp(static_cast<float>(tree.num("x")), wide / 2 + 10, std::max(wide / 2 + 10, w - wide / 2 - 10));
    const float top = std::clamp(static_cast<float>(tree.num("y")) - tall, 52.0f, std::max(52.0f, std::min(floor, h) - tall - 10));
    const auto under = [&](float x, float y, float bw, float bh) { return pointerX_ >= x && pointerX_ < x + bw && pointerY_ >= y && pointerY_ < y + bh; };
    std::vector<Rect> hits;
    std::string told, more;  // of what the pointer is on
    Colour moreInk = kInk;

    // The ways up, under the pictures: lit along what is taken.
    const float stripY = top + tall - kStrip;
    const auto xOf = [&](size_t c) { return mid + (static_cast<float>(c) - (static_cast<float>(columns) - 1) / 2) * column; };
    const auto yOf = [&](int row) { return stripY - kRowTall * static_cast<float>(row + 1) + 6; };
    const auto way = [&](float x0, float y0, float x1, float y1, const std::string& state) {
        const Colour c = state == "built" ? kGold : state == "doing" ? kOrange : state == "closed" || state == "no" ? rgba(0x3A332A) : rgba(0x9A8C70);
        o.line(x0, y0, x1, y1, 6, rgba(0x000000, 170));
        o.line(x0, y0, x1, y1, 3, c);
    };
    for (size_t k = 0; k < nodes.size(); ++k) {
        const size_t c = house ? k : k / 2;
        const int row = house ? 0 : static_cast<int>(k % 2);
        const float x = xOf(c), y = yOf(row) + kTile;
        if (row == 0) way(mid + (x - mid) * 0.35f, stripY + 2, x, y - 4, nodes[k].str("state"));
        else way(x, yOf(0) + 2, x, y - 4, nodes[k].str("state"));
    }
    for (size_t k = 0; k < nodes.size(); ++k) {
        const Json& n = nodes[k];
        const size_t c = house ? k : k / 2;
        const int row = house ? 0 : static_cast<int>(k % 2), branch = static_cast<int>(n.num("branch")), to = static_cast<int>(n.num("to")), price = static_cast<int>(n.num("price"));
        const std::string state = n.str("state"), label = n.str("name");
        const bool built = state == "built", can = state == "can", doing = state == "doing", lit = under(xOf(c) - kTile / 2, yOf(row), kTile, kTile + 16);
        const float x = xOf(c) - kTile / 2, y = yOf(row);
        ui::signButton(o, x, y, kTile, stepPic(to, branch), "", lit, built, !built && !can && !doing, built || doing || state == "closed" ? "" : std::to_string(price));
        if (row == 1 && state != "closed") o.text(x + kTile - 15, y + 4, "II", built ? kGold : kDim, 11);
        if (doing) ui::strength(o, x + 5, y + kTile - 10, kTile - 10, 5, 1, 1, static_cast<float>(tree.num("share")) / 100.0f, kGold);
        const float tw = o.width(label, 11);
        o.rect(xOf(c) - tw / 2 - 4, y + kTile + 2, tw + 8, 15, rgba(0x000000, 150));
        o.text(xOf(c) - tw / 2, y + kTile + 3, label, built ? kGold : can || doing ? kInk : kDim, 11);
        if (can) hits.push_back({x, y, kTile, kTile + 16, kTreeNode + to * 4 + branch});
        if (lit) {
            told = n.str("line");
            more = built ? "" : doing ? "" : can ? std::to_string(price) + " gold, and men to build it" : state == "dear" ? std::to_string(price) + " gold: you have " + std::to_string(gold) : n.str("why");
            if (!can) moreInk = kOrange;
        }
    }

    // The building itself: its sign, its name, and a face for each kind it trains.
    const float sx = mid - stripW / 2;
    ui::board(o, sx, stripY, stripW, kStrip - 6);
    o.image(ui::picture(o, kTradePic[trade]), sx + 12, stripY + 10, 36, 36);
    o.title(sx + 54, stripY + 19, name, kOrange, 17);
    if (under(sx, stripY, 62 + title, kStrip - 6)) told = tree.str("line"), more.clear();
    float x = sx + 62 + title + 14;
    for (const Json& t : trains) {
        const float y = stripY + 7;
        const int cost = static_cast<int>(t.num("cost")), option = static_cast<int>(t.num("option")), days = static_cast<int>(t.num("days"));
        const bool on = t.flag("on"), dear = gold < cost && !on, lit = under(x, y, kFace, kFace);
        ui::board(o, x - 2, y - 2, kFace + 4, kFace + 4, on || (lit && !dear));
        ui::face(o, t.str("type"), rgba(0x3A6FB8), x + 2, y + 2, kFace - 4, dear ? rgba(0x6E675C) : rgba(0xFFFFFF));
        const std::string badge = std::to_string(cost);
        o.rect(x + 1, y + kFace - 14, o.width(badge, 12) + 5, 14, rgba(0x000000, 200));
        o.text(x + 3, y + kFace - 14, badge, dear ? kDim : kGold, 12);
        if (on) ui::strength(o, x + 3, y + 3, kFace - 6, 5, 1, 1, static_cast<float>(t.num("share")) / 100.0f, kGold);
        hits.push_back({x, y, kFace, kFace, kTreeTrain + (on ? 29 : option)});
        if (lit) {
            told = on ? "Training " + t.str("type") + ". Press to stop" : "Train " + t.str("type");
            more = on ? "" : std::to_string(cost) + " gold, " + illyria::game::count(days, "day", "days") + (t.num("levy") > 0 ? ", " + std::to_string(static_cast<int>(t.num("levy"))) + " to be had" : "");
            moreInk = dear ? kOrange : kInk;
        }
        x += kFace + 8;
    }
    if (undo >= 0) {
        const float y = stripY + 12, s = 32;
        const bool lit = under(x + 2, y, s, s), asked = SDL_GetTicks() - undoMs_ < 3000 && undoMs_;
        ui::signButton(o, x + 2, y, s, Pic::Disband, "", lit, asked, false);
        hits.push_back({x + 2, y, s, s, kTreeUndo});
        if (lit) told = tree.str("undoes") + (asked ? "? Press again" : ""), more = std::to_string(undo) + " gold back", moreInk = kInk;
    }
    if (told.empty() && tree.flag("working")) {
        const int hands = static_cast<int>(tree.num("hands"));
        told = hands ? illyria::game::count(hands, "man", "men") + " at work: " + std::to_string(static_cast<int>(tree.num("left"))) + " s" : tree.num("coming") > 0 ? "Men are on their way" : "Nobody is at work: send men to it";
    }
    if (told.empty() && !house) {
        bool any = false;
        for (const Json& n : nodes) any = any || n.str("state") == "built";
        if (!any) told = "Choose one way. It closes the others";
    }
    if (!told.empty()) {
        const float tw = std::max(o.width(told, 13), o.width(more, 12)), bh = more.empty() ? 26.0f : 42.0f, bw = tw + 24, bx = std::clamp(mid - bw / 2, 6.0f, std::max(6.0f, w - bw - 6)), by = top + 28 - bh;
        ui::board(o, bx, by, bw, bh);
        o.text(bx + (bw - o.width(told, 13)) / 2, by + 6, told, kInk, 13);
        if (!more.empty()) o.text(bx + (bw - o.width(more, 12)) / 2, by + 23, more, moreInk, 12);
    }
    hits.push_back({sx, stripY, stripW, kStrip - 6, kTownSwallow});
    const float ways = column * static_cast<float>(columns);
    hits.push_back({mid - ways / 2, top + 28, ways, stripY - top - 28, kTownSwallow});  // (a press between two signs is no press on the town behind them)
    hits_.insert(hits_.begin(), hits.begin(), hits.end());
}

void Hud::treeClick(int what) {
    if (what == kTreeUndo) {
        if (undoMs_ && SDL_GetTicks() - undoMs_ < 3000) illyria_conquest_unbuild(), undoMs_ = 0;
        else undoMs_ = SDL_GetTicks();
        return;
    }
    undoMs_ = 0;
    if (what < kTreeTrain) return illyria_conquest_build((what - kTreeNode) / 4, (what - kTreeNode) % 4);
    const Json camp = read(illyria_conquest_state());
    if (const Json* city = camp.find("city")) illyria_conquest_produce(static_cast<int>(city->num("index")), what - kTreeTrain == 29 ? -1 : what - kTreeTrain);
}

}  // namespace illyria::native
