// Seats and their input streams for the matches (mode.h, docs/NETCODE.md).
#include "illyria/game/mode.h"

#include <algorithm>
#include <cmath>

#include "illyria/game/battle.h"
#include "illyria/game/factions.h"

namespace illyria::game {

namespace {

// The computer's (and the default) army, bought in this order while the points last.
constexpr sim::UnitType kArmyOrder[] = {sim::UnitType::Warrior,   sim::UnitType::Archers,        sim::UnitType::Pikemen,
                                        sim::UnitType::HeavyInfantry, sim::UnitType::Journeyman, sim::UnitType::DwarfGrenadier,
                                        sim::UnitType::Berserker, sim::UnitType::LightCavalry,   sim::UnitType::Archers,
                                        sim::UnitType::Warrior,   sim::UnitType::DwarfGrenadier, sim::UnitType::HeavyCavalry};

int offerOf(sim::UnitType t) {
    const auto& offers = sim::squadOffers();
    for (size_t i = 0; i < offers.size(); ++i)
        if (offers[i].type == t) return static_cast<int>(i);
    return -1;
}

}  // namespace

std::vector<uint8_t> affordable(const std::vector<uint8_t>& picks, int budget) {
    std::vector<uint8_t> out;
    for (uint8_t p : picks) {
        if (p >= sim::squadOffers().size() || sim::squadOffers()[p].cost > budget) continue;
        budget -= sim::squadOffers()[p].cost;
        out.push_back(p);
    }
    return out;
}

std::vector<uint8_t> matchArmy(int budget, int variant) {
    // Round the list from a different place for each team, so they differ a little.
    std::vector<uint8_t> out;
    const size_t n = sizeof kArmyOrder / sizeof kArmyOrder[0];
    for (size_t k = 0, misses = 0; misses < n; ++k) {
        const int o = offerOf(kArmyOrder[(k + static_cast<size_t>(variant) * 3) % n]);
        if (o < 0 || sim::squadOffers()[static_cast<size_t>(o)].cost > budget) {
            ++misses;
            continue;
        }
        misses = 0;
        budget -= sim::squadOffers()[static_cast<size_t>(o)].cost;
        out.push_back(static_cast<uint8_t>(o));
    }
    return out;
}

std::vector<ModeFlag> zoneStakes(const Battle& b) {
    // Tall poles with a bright pennant, about every 14 m, to read over the scrub and between the trees.
    std::vector<ModeFlag> out;
    const float r = b.zoneRadius();
    if (r <= 0) return out;
    const V3 c = b.zoneCentre();
    const int n = std::max(12, static_cast<int>(2 * 3.14159265f * r / 14.0f));
    for (int i = 0; i < n; ++i) {
        const float a = 2 * 3.14159265f * static_cast<float>(i) / static_cast<float>(n);
        ModeFlag f;
        f.base = {c.x + r * std::cos(a), c.y + r * std::sin(a), 0};
        f.base.z = b.heightAt(f.base.x, f.base.y);
        f.colour = {0.3f, 0.65f, 1.0f};
        f.height = 7.0f;
        f.size = 1.8f;
        out.push_back(f);
    }
    return out;
}

sim::Vec3 compass(int eighth) {
    const sim::Fixed o = sim::Fixed::one(), z = sim::Fixed::zero(), r = sim::Fixed::fromRatio(7071, 10000);
    switch (((eighth % 8) + 8) % 8) {
        case 0: return {o, z, z};
        case 1: return {r, r, z};
        case 2: return {z, o, z};
        case 3: return {-r, r, z};
        case 4: return {-o, z, z};
        case 5: return {-r, -r, z};
        case 6: return {z, -o, z};
        default: return {r, -r, z};
    }
}

sim::Vec3 insideField(const sim::Vec3& p, int32_t size, int32_t margin) {
    const sim::Fixed lo = sim::Fixed::fromInt(margin), hi = sim::Fixed::fromInt(size - margin);
    return {std::clamp(p.x, lo, hi), std::clamp(p.y, lo, hi), p.z};
}

V3 teamColour(sim::PlayerId team) { return palette::faction(kSkirmishSeats[team % 4]); }

const char* teamName(sim::PlayerId team) {
    static const char* kNames[4] = {"Blue", "Red", "Gold", "Green"};
    return kNames[team % 4];
}

void SeatedMode::gather(Battle& b, std::vector<sim::Command>& orders) {
    const uint32_t tick = b.world().tick();
    std::vector<sim::SeatInput> inputs;
    if (replaying_) {
        inputs = feed_.at(tick);
        orders.clear();
    } else {
        // The local seat: whatever the player did on the battlefield and the HUD.
        sim::SeatInput local;
        local.tick = tick;
        local.seat = static_cast<uint8_t>(localSeat_);
        local.orders = std::move(orders);
        local.actions = std::move(localActions_);
        orders.clear();
        localActions_.clear();
        if (localSeat_ >= 0 && localSeat_ < static_cast<int>(seats_.size()) && seats_[localSeat_].control == sim::SeatControl::Human)
            inputs.push_back(std::move(local));
        // The computer's seats: their orders land in `orders` (Battle's ai*
        // calls) and are sorted out by whose soldiers they are for.
        // TODO(netcode): only the host plays them, and a remote seat's input
        // for this tick comes from the relay (docs/NETCODE.md).
        if (tick % kThinkTicks == 0) think(b);
        std::vector<sim::SeatInput> computer(seats_.size());
        for (size_t s = 0; s < seats_.size(); ++s) {
            computer[s].tick = tick;
            computer[s].seat = static_cast<uint8_t>(s);
        }
        for (const sim::Command& c : orders) {
            const int s = roster_.seatOf(c.unit);
            if (s >= 0 && s < static_cast<int>(seats_.size()) && seats_[s].control == sim::SeatControl::Computer)
                computer[static_cast<size_t>(s)].orders.push_back(c);
        }
        orders.clear();
        for (const auto& [s, a] : computerActions_)
            if (s >= 0 && s < static_cast<int>(computer.size())) computer[static_cast<size_t>(s)].actions.push_back(a);
        computerActions_.clear();
        for (sim::SeatInput& in : computer)
            if (!in.empty()) inputs.push_back(std::move(in));
    }
    for (const sim::SeatInput& in : inputs) log_.record(in);
    orders = sim::mergeOrders(inputs, seats_, roster_);
    // The mode's actions, in seat order (as mergeOrders), after the orders.
    std::vector<const sim::SeatInput*> bySeat;
    for (const sim::SeatInput& in : inputs) bySeat.push_back(&in);
    std::stable_sort(bySeat.begin(), bySeat.end(), [](const sim::SeatInput* a, const sim::SeatInput* c) { return a->seat < c->seat; });
    for (const sim::SeatInput* in : bySeat)
        if (in->seat < seats_.size() && seats_[in->seat].playing())
            for (const sim::MatchAction& a : in->actions) applyAction(b, in->seat, a);
}

int SeatedMode::raise(Battle& b, int seat, const std::string& name, sim::PlayerId team, sim::UnitType type, int count,
                      V3 at, V3 facing, int rank) {
    const int q = b.addSquad(name, team, type, count, at, facing, rank);
    for (sim::EntityId id : b.squads()[static_cast<size_t>(q)].members) roster_.assign(id, seat);
    if (squadSeat_.size() <= static_cast<size_t>(q)) squadSeat_.resize(static_cast<size_t>(q) + 1, static_cast<int8_t>(sim::kNoSeat));
    squadSeat_[static_cast<size_t>(q)] = static_cast<int8_t>(seat);
    // Seated by someone else: not the local player's to order (an ally's, or a foe's).
    b.setForeign(static_cast<size_t>(q), seat != localSeat_);
    return q;
}

int SeatedMode::seatFor(int wanted) const {
    const int n = static_cast<int>(std::min<size_t>(seats_.size(), sim::kMaxSeats));
    if (wanted >= 0 && wanted < n && seats_[static_cast<size_t>(wanted)].playing()) return wanted;
    for (int s = 0; s < n; ++s)
        if (seats_[static_cast<size_t>(s)].control == sim::SeatControl::Human) return s;
    return 0;
}

void SeatedMode::seatTeams(Battle& b, int teams, const std::array<TeamSeat, sim::kMaxSeats>& asked, int localSeat) {
    bool given = false;
    for (const TeamSeat& s : asked) given = given || s.control != sim::SeatControl::Empty;
    seats_.assign(sim::kMaxSeats, {});
    for (int k = 0; k < sim::kMaxSeats; ++k) {
        const TeamSeat& spec = asked[static_cast<size_t>(k)];
        if (given) seats_[static_cast<size_t>(k)] = {spec.control, static_cast<sim::PlayerId>(std::clamp(spec.team, 0, teams - 1))};
        else if (k < teams) seats_[static_cast<size_t>(k)] = {k == 0 ? sim::SeatControl::Human : sim::SeatControl::Computer, static_cast<sim::PlayerId>(k)};
    }
    // Every team needs someone: the computer sits in for a team nobody took.
    for (int t = 0; t < teams; ++t) {
        bool taken = false;
        for (const sim::Seat& s : seats_) taken = taken || (s.playing() && s.team == t);
        if (taken) continue;
        for (sim::Seat& s : seats_)
            if (!s.playing()) {
                s = {sim::SeatControl::Computer, static_cast<sim::PlayerId>(t)};
                break;
            }
    }
    setLocalSeat(b, seatFor(localSeat));
}

std::vector<SeatedMode::Raised> SeatedMode::raiseTeam(Battle& b, int team, const sim::Vec3& at, const sim::Vec3& in, int budget,
                                                      const std::vector<uint8_t>& localArmy, bool alike, int hand) {
    std::vector<Raised> out;
    const sim::Vec3 r = hand < 0 ? -rightOf(in) : rightOf(in);
    int seatsOn = 0;
    for (const sim::Seat& s : seats_) seatsOn += s.playing() && s.team == team;
    int k = 0, nth = 0;
    for (int seat = 0; seat < static_cast<int>(seats_.size()) && seat < sim::kMaxSeats; ++seat) {
        const sim::Seat& s = seats_[static_cast<size_t>(seat)];
        if (!s.playing() || s.team != team) continue;
        const int share = budget / seatsOn + (nth == 0 ? budget % seatsOn : 0);
        const std::vector<uint8_t> army = seat == localSeat_ && s.control == sim::SeatControl::Human && !localArmy.empty()
                                              ? affordable(localArmy, share)
                                              : matchArmy(share, alike ? nth : team + seat);
        ++nth;
        for (uint8_t pick : army) {
            const sim::Offer& o = sim::squadOffers()[pick];
            const sim::Vec3 p = at + in * sim::Fixed::fromInt(9 + (k / 3) * 11) + r * sim::Fixed::fromInt((k % 3 - 1) * 15);
            const std::string name = std::string(teamName(static_cast<sim::PlayerId>(team))) + " " + sim::unitTypeName(o.type);
            const int q = raise(b, seat, name, static_cast<sim::PlayerId>(team), o.type, o.count, toV3(firmGround(b.region(), p, 24)), toV3(in));
            out.push_back({q, o.type, k});
            ++k;
        }
    }
    return out;
}

void SeatedMode::setLocalSeat(Battle& b, int seat) {
    if (seat < 0 || seat >= static_cast<int>(seats_.size())) return;
    localSeat_ = seat;
    b.setLocalSide(seats_[static_cast<size_t>(seat)].team);
    for (size_t q = 0; q < squadSeat_.size(); ++q) b.setForeign(q, squadSeat_[q] != seat);
}

void SeatedMode::hashSeats(sim::StateHasher& h) const {
    h.addU64(seats_.size());
    for (const sim::Seat& s : seats_) {
        h.addU64(static_cast<uint64_t>(s.control));
        h.addU64(s.team);
    }
    roster_.hash(h);
}

}  // namespace illyria::game
