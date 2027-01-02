// Saved games: the conquest's whole state, written as compact bytes (varints,
// length-prefixed strings) in base64 so a browser can keep it as text. What
// the map decides (terrain, rivers, hexes' shape, outposts) is rebuilt by the
// constructor from the same continent and seed; everything that changes as
// the war goes on is written here. The save ends with the conquest's
// checksum: a restored conquest must hash the same, or the save is refused.
#include <memory>
#include <string>
#include <vector>

#include "illyria/sim/conquest.h"
#include "illyria/sim/hash.h"

namespace illyria::sim {

namespace {

// 2: the one clock (30 ticks a second, 3600 a day) and marches timed at the
// battle's speeds: a stack's progress is a time, not movement points.
constexpr const char* kMagic = "ILC9.";  // bump the digit when the layout changes
// Older saves are a player's game all the same: they are read as they were written and brought up in memory, here and
// nowhere else. Two older layouts are read. "ILC8." is before a squad's history was kept (Army::battles, foughtTick):
// the history begins at nothing. Layout 7 (under either magic) is before what each man carries was kept (Man::satchels,
// Man::ammo): every load is full. A realm that already keeps more of a capped kind than it now may (six grenadiers to a
// squad, three wizards) keeps them and trains no more (Conquest::atCap). What is saved is the layout of today. Anything
// older is refused.
constexpr const char* kMagic8 = "ILC8.";
// 8: what each man still carries; 7: the orders waiting behind each man's own (Unit::queue); 6: where a stack's men are
// middled (px, py), which a stack afloat keeps as it last was on land; 5: the gates the player holds open or shut; 4: every
// man is a unit, saved where he stands; 3: who plays (Conquest::Setup)
// 9: the fire: what burns (pools, squares alight, trees and shrubs) and what has burnt (the ground, the fallen trees).
// A save of layout 8 has none of it and is read as it was written: nothing burning, nothing burnt.
// 10: the fire option (units.h fireOption), written after the fire and before the checksum: the squads that have it, the
// fire arrows each of their archers has left, the towns training a squad with it. A save of an older layout is of the
// game in which every rider carried a bottle and every archer fire arrows: its light cavalry and its archers load as
// squads with the option, what their riders have thrown still thrown, so nobody loses his stores by loading. Such a
// save's checksum is of the state before that (the bytes' seal has vouched for them) and is not asked for.
// 11: a fallen tree's pose (it falls as a log: SceneryFire's tipFrom .. stage). A save of layout 9 or 10 has its trees
// down laid where they would have come to rest, as it is loaded (World::restoreFire).
// 12: the fields where men fell, who has risen from them and who is burying them (conquest_dead.cpp), after the fire option.
// An older save has none: the dead of the war so far lie quiet.
// 13: the landless war and the wild (Conquest::Setup::landless, ::wild; the seats, the places, the creatures' stacks:
// conquest_wild.cpp), last before the checksum. An older save is of a war with neither, and plays on by those rules.
// 14: the holes blasts have dug and which of the scenery a blast threw down (world_blast.cpp), after the wild. An older
// save has neither: whole land, and what is down was burnt.
// 15: the ruins among the places of the wild, and how many of their bands have come out (Conquest::ruinStep). An older
// save's ruins are searched with dice, as they were when it was made.
// 16: what the players' men have seen of the land (conquest_fog.cpp), after the holes: the runs of dark and of known squares by
// turns; who is burying whom, and the graves (conquest_dead.cpp). An older save's player knows what his men see as it is loaded.
// 17: a ruin's tomb and its light, and who stands at which post there (conquest_ruins.cpp), last before the checksum. An older
// save's ruins that had been roused have their tombs shut yet, with the last of their bands behind the door.
// 18: when each grave was filled in, with it. An older save's graves are old ones, grown over.
// 20: the ports the lords landed at (conquest_ports.cpp), last before the checksum. An older save's lords camped inland, and
// their war has none.
constexpr uint32_t kFormat = Conquest::kSaveLayout;
constexpr uint32_t kFormatBanners = 22;  // banners raised on the open land (conquest_banners.cpp)
constexpr uint32_t kFormatHire = 23;  // the level of a hero for hire
constexpr uint32_t kFormatTrees = 24;  // the towns' buildings, what squads were taught, heroes on their way back (conquest_trees.cpp)
constexpr uint32_t kFormatPorts = 20;
constexpr uint32_t kFormatFrost = 21;  // which towns are frozen yet (conquest_darkness.cpp); in an older save, those nobody holds
constexpr uint32_t kFormatSouls = 18;
constexpr uint32_t kFormatHeads = 19;  // the dead blown apart, and those the water has
constexpr uint32_t kFormatTombs = 17;
constexpr uint32_t kFormatFog = 16;
constexpr uint32_t kFormatRuins = 15;
constexpr uint32_t kFormatBlast = 14;
constexpr uint32_t kFormatWild = 13;
constexpr uint32_t kFormatBeforeWild = 12;
constexpr uint32_t kFormatBeforeDead = 11;
constexpr uint32_t kFormatBeforeFall = 10;
constexpr uint32_t kFormatBeforeOption = 9;
constexpr uint32_t kFormatBeforeFire = 8;
constexpr uint32_t kFormatBeforeStores = 7;

// A rider's mount goes in one number with his own life (what a save from before mounts had lives of their own reads as: whole).
constexpr int32_t kMountPlace = 1 << 14, kWholeRider = kMountPlace - 1;
int32_t packedLife(const Man& m) {
    if (m.mount < 0 || m.hp == 0) return m.hp;
    return (m.hp < 0 ? kWholeRider : m.hp) + (m.mount + 1) * kMountPlace;
}
void unpackLife(Man& m, int32_t v) {
    m.hp = v;
    m.mount = -1;
    if (v < kMountPlace) return;
    m.mount = v / kMountPlace - 1;
    m.hp = v % kMountPlace == kWholeRider ? -1 : v % kMountPlace;
}

class Writer {
public:
    void u(uint64_t v) {
        while (v >= 0x80) {
            bytes_.push_back(static_cast<uint8_t>(v | 0x80));
            v >>= 7;
        }
        bytes_.push_back(static_cast<uint8_t>(v));
    }
    void i(int64_t v) { u((static_cast<uint64_t>(v) << 1) ^ static_cast<uint64_t>(v >> 63)); }  // zigzag
    void b(bool v) { u(v ? 1 : 0); }
    void str(const std::string& s) {
        u(s.size());
        bytes_.insert(bytes_.end(), s.begin(), s.end());
    }
    const std::vector<uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<uint8_t> bytes_;
};

class Reader {
public:
    explicit Reader(std::vector<uint8_t> bytes) : bytes_(std::move(bytes)) {}
    uint64_t u() {
        uint64_t v = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at_ >= bytes_.size()) {
                ok_ = false;
                return 0;
            }
            const uint8_t c = bytes_[at_++];
            v |= static_cast<uint64_t>(c & 0x7F) << shift;
            if (!(c & 0x80)) return v;
        }
        ok_ = false;
        return 0;
    }
    int64_t i() {
        const uint64_t z = u();
        return static_cast<int64_t>(z >> 1) ^ -static_cast<int64_t>(z & 1);
    }
    int32_t i32() { return static_cast<int32_t>(i()); }
    uint32_t u32() { return static_cast<uint32_t>(u()); }
    uint8_t u8() { return static_cast<uint8_t>(u()); }
    bool b() { return u() != 0; }
    std::string str() {
        const uint64_t n = u();
        if (n > bytes_.size() - at_) {
            ok_ = false;
            return {};
        }
        std::string s(bytes_.begin() + static_cast<std::ptrdiff_t>(at_), bytes_.begin() + static_cast<std::ptrdiff_t>(at_ + n));
        at_ += n;
        return s;
    }
    // A count of things to follow, refused when the save could not hold that many.
    size_t count() {
        const uint64_t n = u();
        if (n > bytes_.size() - at_) {
            ok_ = false;
            return 0;
        }
        return static_cast<size_t>(n);
    }
    // A unit type, refusing the save when it names none.
    UnitType type(bool orNone = false) {
        const uint64_t t = u();
        if (t > static_cast<uint64_t>(UnitType::Count) || (t == static_cast<uint64_t>(UnitType::Count) && !orNone)) ok_ = false;
        // The retired legion's men are grenadiers now (units.h retired()).
        if (ok_ && t == static_cast<uint64_t>(UnitType::Dwarves)) return UnitType::DwarfGrenadier;
        return ok_ ? static_cast<UnitType>(t) : UnitType::LightInfantry;
    }
    bool ok() const { return ok_; }
    void refuse() { ok_ = false; }
    bool stores = true;  // the save being read says what each man carries (layout 8)
    bool done() const { return at_ == bytes_.size(); }

private:
    std::vector<uint8_t> bytes_;
    size_t at_ = 0;
    bool ok_ = true;
};

const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string toBase64(const std::vector<uint8_t>& in) {
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (size_t k = 0; k < in.size(); k += 3) {
        const uint32_t n = (static_cast<uint32_t>(in[k]) << 16) | (k + 1 < in.size() ? static_cast<uint32_t>(in[k + 1]) << 8 : 0u) |
                           (k + 2 < in.size() ? in[k + 2] : 0u);
        out += kB64[(n >> 18) & 63];
        out += kB64[(n >> 12) & 63];
        out += k + 1 < in.size() ? kB64[(n >> 6) & 63] : '=';
        out += k + 2 < in.size() ? kB64[n & 63] : '=';
    }
    return out;
}

bool fromBase64(const std::string& in, size_t from, std::vector<uint8_t>& out) {
    uint32_t acc = 0;
    int bits = 0;
    for (size_t k = from; k < in.size(); ++k) {
        const char c = in[k];
        if (c == '=') break;
        int v = -1;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else return false;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>(acc >> bits));
        }
    }
    return true;
}

void writeVec(Writer& w, const Vec3& v) {
    w.i(v.x.raw);
    w.i(v.y.raw);
    w.i(v.z.raw);
}

Vec3 readVec(Reader& r) {
    Vec3 v;
    v.x.raw = r.i();
    v.y.raw = r.i();
    v.z.raw = r.i();
    return v;
}

// A queued order (Unit::queue). Never an attack on a soldier: those are not kept (Man::queue).
void writeCommand(Writer& w, const Command& c) {
    w.u(static_cast<uint64_t>(c.type));
    writeVec(w, c.target);
    w.i(c.speed.raw);
    w.b(c.march);
    writeVec(w, c.marchFrom);
    writeVec(w, c.marchTo);
    writeVec(w, c.face);
    w.b(c.force);
    w.u(static_cast<uint64_t>(c.object));
    w.i(c.objectIndex);
    w.u(static_cast<uint64_t>(c.gatePin));
}

Command readCommand(Reader& r) {
    Command c;
    const uint64_t type = r.u();
    // (What may wait in a queue: the orders to a place. A stance, a call, a hold of fire never wait.)
    if ((type > static_cast<uint64_t>(Command::Type::SetGate) && type != static_cast<uint64_t>(Command::Type::Detonate) &&
         type != static_cast<uint64_t>(Command::Type::TakeSatchel)) ||
        type == static_cast<uint64_t>(Command::Type::AttackUnit))
        r.refuse();
    c.type = static_cast<Command::Type>(type);
    c.target = readVec(r);
    c.speed.raw = r.i();
    c.march = r.b();
    c.marchFrom = readVec(r);
    c.marchTo = readVec(r);
    c.face = readVec(r);
    c.force = r.b();
    const uint64_t object = r.u();
    if (object > static_cast<uint64_t>(Command::Object::Obstacle)) r.refuse();
    c.object = static_cast<Command::Object>(object);
    c.objectIndex = r.i32();
    const uint64_t pin = r.u();
    if (pin > static_cast<uint64_t>(Command::GatePin::Shut)) r.refuse();
    c.gatePin = static_cast<Command::GatePin>(pin);
    return c;
}

void writeArmy(Writer& w, const Army& a) {
    w.u(a.id);
    w.u(static_cast<uint64_t>(a.type));
    w.str(a.name);
    w.i(a.soldiers);
    w.i(a.fullStrength);
    w.i(a.kills);
    w.i(a.rank);
    w.i(a.battles);
    w.u(a.foughtTick);
    w.i(a.blessings);
    w.u(a.bornDay);
    w.b(a.ally);
    w.u(a.temples);
    w.u(a.artifacts.size());
    for (uint8_t k : a.artifacts) w.u(k);
    w.u(a.men.size());
    for (const Man& m : a.men) {
        w.u(m.id);
        w.i(packedLife(m));
        w.i(m.kills);
        w.i(m.morale);
        w.i(m.rank);
        w.b(m.placed || m.unit != 0);  // (he has a place: where he stands, or stood when he went aboard)
        w.i(m.ax);
        w.i(m.ay);
        w.i(m.fx);
        w.i(m.fy);
        w.i(m.satchels);
        w.i(m.ammo);
        w.u(m.queue.size());
        for (const Command& c : m.queue) writeCommand(w, c);
    }
}

Army readArmy(Reader& r, bool history) {
    Army a;
    a.id = r.u32();
    a.type = r.type();
    a.name = r.str();
    a.soldiers = r.i32();
    a.fullStrength = r.i32();
    a.kills = r.i32();
    a.rank = r.i32();
    if (history) {  // (a save of the layout before: no battles yet, as a squad just raised)
        a.battles = r.i32();
        a.foughtTick = r.u32();
    }
    a.blessings = r.i32();
    a.bornDay = r.u32();
    a.ally = r.b();
    a.temples = r.u8();
    a.artifacts.resize(r.count());
    for (uint8_t& k : a.artifacts) k = r.u8();
    a.men.resize(r.count());
    for (Man& m : a.men) {
        m.id = r.u32();
        unpackLife(m, r.i32());
        m.kills = r.i32();
        m.morale = r.i32();
        m.rank = r.i32();
        m.placed = r.b();
        m.ax = m.bx = r.i32();
        m.ay = m.by = r.i32();
        m.fx = r.i32();
        m.fy = r.i32();
        if (r.stores) {
            m.satchels = r.i32();
            m.ammo = r.i32();
        }
        const size_t waiting = r.count();
        if (waiting > World::kMaxQueuedOrders) r.refuse();
        for (size_t k = 0; k < waiting && r.ok() && waiting <= World::kMaxQueuedOrders; ++k) m.queue.push_back(readCommand(r));
    }
    return a;
}

uint64_t sealOf(const std::vector<uint8_t>& bytes) {
    StateHasher h;
    for (uint8_t b : bytes) h.addU64(b);
    return h.value();
}

// What the map is: a save is for this continent only.
uint64_t mapPrint(const Conquest& c) {
    StateHasher h;
    h.addI64(c.width());
    h.addI64(c.height());
    h.addU64(c.cities().size());
    h.addU64(c.sites().size());
    h.addU64(c.hexes().size());
    h.addU64(c.sides().size());
    for (int32_t y = 0; y < c.height(); y += 7)
        for (int32_t x = 0; x < c.width(); x += 7) h.addU64(static_cast<uint64_t>(c.terrainAt(x, y)) | (c.navigable(x, y) ? 0x100u : 0u));
    for (const Conquest::CityState& s : c.cities()) {
        h.addI64(s.cx);
        h.addI64(s.cy);
    }
    return h.value();
}

}  // namespace

int32_t Conquest::savedPlayer(const std::string& text) {
    const std::string magic = kMagic;
    std::vector<uint8_t> bytes;
    if ((text.compare(0, magic.size(), magic) != 0 && text.compare(0, magic.size(), kMagic8) != 0) || !fromBase64(text, magic.size(), bytes) || bytes.size() < 8) return -1;
    Reader r(std::move(bytes));
    r.u(), r.u();  // (the layout, the seed)
    const uint64_t player = r.u();
    return r.ok() && player < 8 ? static_cast<int32_t>(player) : -1;
}

std::string Conquest::save(uint32_t layout) {
    if (layout == 0) layout = kFormat;
    if (layout < kFormatBeforeFire || layout > kFormat) return {};
    reseatAll();  // nothing of a moment is kept (arrows in the air, cooldowns): the men are saved where they stand
    Writer w;
    w.u(layout);
    w.u(seed_);
    w.u(setup_.player);
    w.u(setup_.enemies);
    if (layout >= kFormatWild) w.u((setup_.landless ? 1u : 0u) | (setup_.wild ? 2u : 0u));
    w.u(mapPrint(*this));
    w.u(tick_);
    w.u(nextId_);
    w.u(rng_.state());
    w.u(rng_.increment());
    w.u(aiRng_.state());
    w.u(aiRng_.increment());
    w.u(sides_.size());
    for (const Side& s : sides_) {
        w.str(s.name);
        w.i(s.gold);
        w.b(s.alive);
        w.b(s.human);
        w.u(static_cast<uint64_t>(s.difficulty));
        w.i(s.deserted);
    }
    w.u(cities_.size());
    for (const CityState& c : cities_) {
        w.u(c.owner);
        w.i(c.defense);
        w.i(c.income);
        w.u(c.options.size());
        for (const Option& o : c.options) {
            w.u(static_cast<uint64_t>(o.type));
            w.i(o.days);
            w.i(o.cost);
            w.i(o.left);
        }
        w.i(c.producing);
        w.i(c.progress);
        w.i(c.cx);
        w.i(c.cy);
        w.i(c.vectorTo);
        w.b(c.port);
        w.i(c.hx);
        w.i(c.hy);
        w.i(c.boatDays);
        w.u(c.banner);
        w.i(c.bannerProgress);
    }
    w.u(stacks_.size());
    for (const Stack& s : stacks_) {
        w.u(s.id);
        w.u(s.owner);
        w.i(s.cx);
        w.i(s.cy);
        w.u(s.armies.size());
        for (const Army& a : s.armies) writeArmy(w, a);
        w.u(s.path.size());
        for (const auto& p : s.path) {
            w.i(p.first);
            w.i(p.second);
        }
        w.i(s.progress);
        w.b(s.garrison);
        w.u(s.boat);
        w.i(s.hx);
        w.i(s.hy);
        w.i(s.px);
        w.i(s.py);
    }
    w.u(fights_.size());
    for (const Fight& f : fights_) {
        w.u(f.attacker);
        w.u(f.defender);
        w.i(f.city);
        w.u(f.day);
    }
    w.u(armiesRaised_.size());
    for (int32_t n : armiesRaised_) w.i(n);
    w.u(transits_.size());
    for (const Transit& t : transits_) {
        w.u(t.owner);
        w.i(t.from);
        w.i(t.to);
        w.u(t.arriveDay);
        writeArmy(w, t.army);
    }
    w.u(sites_.size());
    for (const SiteState& s : sites_) {
        w.b(s.searched);
        w.i(s.guardian);
        w.u(s.bit);
        w.b(s.gifted);
    }
    w.u(loot_.size());
    for (const Loot& l : loot_) {
        w.i(l.cx);
        w.i(l.cy);
        w.u(l.artifact);
    }
    w.u(deeds_.size());
    for (const Deed& d : deeds_) {
        w.u(d.day);
        w.u(d.side);
        w.str(d.text);
    }
    w.u(offers_.size());
    for (const Offer& o : offers_) {
        w.b(o.open);
        w.i(o.city);
        w.i(o.price);
        w.str(o.name);
        w.u(o.companion == UnitType::Count ? kNoCompanionCode : static_cast<uint64_t>(o.companion));
        w.i(o.companions);
    }
    w.u(artifactFound_.size());
    for (uint8_t f : artifactFound_) w.u(f);
    w.i(heroesHired_);
    w.u(boats_.size());
    for (const Boat& b : boats_) {
        w.u(b.id);
        w.u(b.owner);
        w.str(b.name);
        w.i(b.cx);
        w.i(b.cy);
        w.i(b.port);
        w.u(b.stack);
    }
    w.u(boatsBuilt_.size());
    for (int32_t n : boatsBuilt_) w.i(n);
    w.i(voyages_);
    {
        std::vector<int32_t> gates;
        gateHps(gates);
        w.u(gates.size());
        for (int32_t g : gates) w.i(g);  // (pairs: gate, hit points left)
        gatePinList(gates);
        w.u(gates.size());
        for (int32_t g : gates) w.i(g);  // (pairs: gate, how it is held)
    }
    w.u(hexes_.size());
    for (const Hex& h : hexes_) {
        w.u(h.owner);
        w.i(h.claim);
    }
    if (layout >= kFormatBeforeOption) {
        // The fire (world_fire.cpp), as the world holds it after reseatAll: times from the world's tick 0.
        const World& wd = *world_;
        w.u(wd.firePools().size());
        for (const FirePool& f : wd.firePools()) {
            w.u(f.id);
            w.u(static_cast<uint64_t>(f.source));
            w.u(f.owner);
            w.i(f.at.x.raw);
            w.i(f.at.y.raw);
            w.i(f.at.z.raw);
            w.i(f.lit);
            w.i(f.ends);
            w.i(f.burn);
            w.i(f.burnTicks);
            w.i(f.start.raw);
            for (const Fixed v : f.reach) w.i(v.raw);
            for (const int32_t v : f.grow) w.i(v);
            w.u(f.seed);
            // (The squares it has lit or found bare: 0, 1 or 2 each, four to a byte.)
            for (size_t k = 0; k < f.reached.size(); k += 4) {
                uint64_t b = 0;
                for (size_t j = 0; j < 4 && k + j < f.reached.size(); ++j) b |= static_cast<uint64_t>(f.reached[k + j] & 3) << (2 * j);
                w.u(b);
            }
        }
        w.u(wd.fireCells().size());
        for (const FireCell& c : wd.fireCells()) {
            w.i(c.x);
            w.i(c.y);
            w.i(c.lit);
            w.i(c.out);
            w.u(c.pool);
            w.b(c.again);
        }
        // Burnt ground, row by row (the world keeps it so once it is cleared): runs of squares side by side.
        const std::vector<BurntCell>& burnt = wd.burntGround();
        size_t runs = 0;
        for (size_t k = 0; k < burnt.size(); ++k) runs += k == 0 || burnt[k].y != burnt[k - 1].y || burnt[k].x != burnt[k - 1].x + 1;
        w.u(runs);
        for (size_t k = 0; k < burnt.size();) {
            size_t n = 1;
            while (k + n < burnt.size() && burnt[k + n].y == burnt[k].y && burnt[k + n].x == burnt[k + n - 1].x + 1) ++n;
            w.i(burnt[k].x);
            w.i(burnt[k].y);
            w.u(n);
            k += n;
        }
        w.u(wd.sceneryFires().size());
        for (const SceneryFire& sf : wd.sceneryFires()) {
            w.u(sf.obstacle);
            w.u(static_cast<uint64_t>(sf.state));
            w.i(sf.lit);
            w.i(sf.falls);
            w.i(sf.out);
            w.i(sf.dir.x.raw);
            w.i(sf.dir.y.raw);
            w.b(sf.rekindled);
            if (layout < kFormatBeforeDead) continue;  // (layout 9 and 10: no fall's pose)
            w.i(sf.tipFrom.raw);
            w.i(sf.lean.raw);
            for (const Vec3* v : {&sf.landTop, &sf.foot, &sf.top}) w.i(v->x.raw), w.i(v->y.raw), w.i(v->z.raw);
            w.i(sf.lands);
            w.i(sf.settles);
            w.i(sf.leansOn);
            w.u(sf.stage);
        }
    }
    if (layout >= kFormatBeforeFall) {
        // The fire option: three lists, empty in a war where nobody has bought it.
        std::vector<const Army*> all;
        for (const Stack& s : stacks_)
            for (const Army& a : s.armies) all.push_back(&a);
        for (const Transit& t : transits_) all.push_back(&t.army);
        size_t with = 0, short_ = 0, towns = 0;
        for (const Army* a : all) {
            with += a->fire;
            for (const Man& m : a->men) short_ += m.arrows >= 0;
        }
        for (const CityState& c : cities_) towns += c.fire;
        w.u(with);
        for (const Army* a : all)
            if (a->fire) w.u(a->id);
        w.u(short_);
        for (const Army* a : all)
            for (const Man& m : a->men)
                if (m.arrows >= 0) w.u(m.id), w.i(m.arrows);
        w.u(towns);
        for (size_t i = 0; i < cities_.size(); ++i)
            if (cities_[i].fire) w.u(i);
    }
    if (layout > kFormatBeforeDead) {
        w.u(fields_.size());
        for (const Field& f : fields_) {
            w.u(f.id);
            w.i(f.x);
            w.i(f.y);
            w.u(f.last);
            if (layout < kFormatFog) w.i(0);
            w.u(f.stack);
            w.b(f.woke);
            w.b(f.told);
            w.u(f.sides);
            w.str(f.lord);
            w.u(f.lie.size());
            for (const Fallen& d : f.lie) {
                w.u(d.man);
                w.u(d.owner);
                w.u(static_cast<uint64_t>(d.type));
                w.i(d.rank);
                w.i(d.x);
                w.i(d.y);
                if (layout >= kFormatFog) w.u(d.by), w.i(d.dug), w.i(d.wait), w.i(d.gx), w.i(d.gy);
                if (layout >= kFormatHeads) w.b(d.blown), w.b(d.lost);
            }
        }
        size_t n = 0;
        for (const Stack& s : stacks_) n += s.field || s.burying;
        w.u(n);
        for (size_t i = 0; i < stacks_.size(); ++i)
            if (stacks_[i].field || stacks_[i].burying) {
                w.u(i), w.u(stacks_[i].field), w.u(stacks_[i].burying);
                if (layout >= kFormatFog) w.b(stacks_[i].interred);
            }
        if (layout >= kFormatFog) {
            w.u(mounds_.size());
            for (const Mound& m : mounds_) {
                w.u(m.man), w.i(m.x), w.i(m.y);
                if (layout >= kFormatSouls) w.u(m.at);
            }
        }
    }
    if (layout >= kFormatWild) {
        for (const Side& s : sides_) w.i(s.seat), w.u(s.peace);
        w.u(static_cast<uint64_t>(std::count_if(places_.begin(), places_.end(), [&](const Place& p) { return layout >= kFormatRuins || p.kind != Place::Kind::Ruin; })));
        for (const Place& p : places_) {
            if (layout < kFormatRuins && p.kind == Place::Kind::Ruin) continue;
            w.u(static_cast<uint64_t>(p.kind));
            w.i(p.x);
            w.i(p.y);
            w.i(p.gold);
            w.u(p.stack);
            w.u(p.found);
            w.b(p.taken);
            w.u(p.holder);
            w.i(p.hold);
            w.u(p.dry);
            if (p.kind == Place::Kind::Ruin) w.i(p.site), w.u(p.wave);
        }
        size_t n = 0;
        for (const Stack& s : stacks_) n += s.wild != Stack::Wild::None;
        w.u(n);
        for (size_t i = 0; i < stacks_.size(); ++i)
            if (const Stack& s = stacks_[i]; s.wild != Stack::Wild::None) w.u(i), w.u(static_cast<uint64_t>(s.wild)), w.i(s.wx), w.i(s.wy), w.u(s.until);
    }
    if (layout >= kFormatBlast) {
        w.u(world_->craters().size());
        for (const Crater& k : world_->craters()) w.i(k.at.x.raw), w.i(k.at.y.raw), w.i(k.reach.raw), w.i(k.depth.raw), w.i(k.tick);
        const auto& down = world_->sceneryFires();
        w.u(static_cast<uint64_t>(std::count_if(down.begin(), down.end(), [](const SceneryFire& s) { return s.blown; })));
        for (size_t i = 0; i < down.size(); ++i)
            if (down[i].blown) w.u(i);
    }
    if (layout >= kFormatFog)
        for (size_t side = 0; side < sides_.size() && side < seen_.size(); ++side) {
            std::vector<uint64_t> runs;
            bool known = false;
            uint64_t n = 0;
            for (const Sight at : seen_[side]) {
                if ((at != Sight::Dark) != known) runs.push_back(n), n = 0, known = !known;
                ++n;
            }
            if (!seen_[side].empty()) runs.push_back(n);
            w.u(runs.size());
            for (const uint64_t run : runs) w.u(run);
        }
    if (layout >= kFormatTombs) {
        for (const Place& p : places_)
            if (p.kind == Place::Kind::Ruin) w.u(p.open), w.u(p.glow), w.u(p.light), w.u(p.opener);
        size_t n = 0;
        const auto each = [&](const auto& f) {
            for (const Stack& s : stacks_)
                for (const Army& a : s.armies)
                    for (const Man& m : a.men)
                        if (m.post) f(m);
        };
        each([&](const Man&) { ++n; });
        w.u(n);
        each([&](const Man& m) { w.u(m.id), w.u(m.post); });
        w.u(static_cast<uint64_t>(std::count_if(stacks_.begin(), stacks_.end(), [](const Stack& s) { return s.answer != Stack::Answer::None; })));
        for (size_t i = 0; i < stacks_.size(); ++i)
            if (const Stack& s = stacks_[i]; s.answer != Stack::Answer::None)
                w.u(i), w.u(static_cast<uint64_t>(s.answer)), w.i(s.shotX), w.i(s.shotY), w.u(s.shotTick), w.u(s.answerTick);
    }
    if (layout >= kFormatPorts) {
        w.u(ports_.size());
        for (const Port& p : ports_) w.u(p.side), w.i(p.cx), w.i(p.cy), w.i(p.bx), w.i(p.by), w.i(p.x), w.i(p.y), w.i(p.ox), w.i(p.oy), w.i(p.length), w.b(p.left);
    }
    if (layout >= kFormatFrost) {
        for (const CityState& c : cities_) w.b(c.frozen), w.i(c.blessing), w.u(c.thawed);
        for (const Stack& s : stacks_)  // (the town a garrison keeps, which it may be out of)
            if (s.garrison) w.i(s.wx), w.i(s.wy);
    }
    if (layout >= kFormatBanners) {
        w.u(landBanners_.size());
        for (const LandBanner& b : landBanners_) w.u(b.id), w.u(b.owner), w.i(b.x), w.i(b.y), w.i(b.up);
    }
    if (layout >= kFormatHire)
        for (const Offer& o : offers_) w.i(o.rank);
    if (layout >= kFormatTrees) {
        for (const CityState& c : cities_) {
            w.u(c.buildings.size());
            for (const Building& b : c.buildings)
                w.i(b.house), w.u(static_cast<uint64_t>(b.trade)), w.u(b.branch), w.u(b.step), w.u(b.next), w.b(b.working), w.b(b.made), w.b(b.spent), w.i(b.work), w.i(b.paidTrade), w.i(b.paidBranch), w.i(b.rent);
        }
        for (const Stack& s : stacks_)
            for (const Army& a : s.armies) w.u(a.drill);
        for (const Transit& t : transits_) w.u(t.army.drill);
        w.u(returns_.size());
        for (const Return& x : returns_) w.u(x.side), w.u(x.day), w.i(x.rank), w.i(x.kills), w.i(x.blessings), w.str(x.name);
    }
    w.u(checksum());
    // And the bytes' own hash, for damage to what the checksum does not cover (names, the news).
    std::vector<uint8_t> bytes = w.bytes();
    const uint64_t seal = sealOf(bytes);
    for (int k = 0; k < 8; ++k) bytes.push_back(static_cast<uint8_t>(seal >> (8 * k)));
    return kMagic + toBase64(bytes);
}

std::unique_ptr<Conquest> Conquest::load(const Continent& continent, const std::string& text, std::string* error) {
    const auto fail = [&](const char* why) {
        if (error) *error = why;
        return std::unique_ptr<Conquest>();
    };
    const std::string magic = kMagic;
    std::vector<uint8_t> bytes;
    // The layout before this one is read and brought up to date in memory (its squads' histories begin at nothing).
    const bool before = text.compare(0, magic.size(), kMagic8) == 0;
    // An older layout still ("ILC2." before the men were on the land) is a conquest all the same: say so.
    if (!before && text.compare(0, magic.size(), magic) != 0 && text.compare(0, 3, magic, 0, 3) == 0) return fail("saved by another version of the game");
    if ((!before && text.compare(0, magic.size(), magic) != 0) || !fromBase64(text, magic.size(), bytes)) return fail("not a saved conquest");
    if (bytes.size() < 8) return fail("damaged (cut short)");
    uint64_t seal = 0;
    for (int k = 0; k < 8; ++k) seal |= static_cast<uint64_t>(bytes[bytes.size() - 8 + static_cast<size_t>(k)]) << (8 * k);
    bytes.resize(bytes.size() - 8);
    if (seal != sealOf(bytes)) return fail("damaged");
    Reader r(std::move(bytes));
    const uint64_t format = r.u();
    if (format < kFormatBeforeStores || format > kFormat) return fail("saved by another version of the game");
    if (before && format != kFormatBeforeStores) return fail("saved by another version of the game");
    r.stores = format >= kFormatBeforeFire;
    const uint64_t seed = r.u();
    Conquest::Setup setup;
    setup.player = static_cast<uint8_t>(r.u());
    setup.enemies = static_cast<uint8_t>(r.u());
    if (setup.player >= 8) return fail("damaged (players)");
    if (format >= kFormatWild) {
        const uint64_t how = r.u();
        setup.landless = how & 1;
        setup.wild = how & 2;
    }
    auto c = std::make_unique<Conquest>(continent, seed, setup);
    c->world_.reset();  // (made in the laying of the wild: made again when wanted, with the gates, fires and places of the save)
    // The print of the island as the saving build drew it. The game has one Illyria: a print that is not today's is an
    // earlier drawing of the same island (a river straightened, a road moved, ground cleared before a castle), and the
    // save is a player's game all the same. It is read, and what it keeps of the land (where its stacks and men stand)
    // is put on the land as it is now: settleOnRedrawnLand. Only an island with other towns, sites or lands is another
    // map (the counts and the towns' cells, below).
    const bool redrawn = r.u() != mapPrint(*c);
    const char* const otherMap = "saved on another map of Illyria (an older version of the game)";
    c->tick_ = r.u32();
    c->nextId_ = r.u32();
    {
        const uint64_t s = r.u(), inc = r.u();
        c->rng_ = Rng::fromState(s, inc);
        const uint64_t as = r.u(), ainc = r.u();
        c->aiRng_ = Rng::fromState(as, ainc);
    }
    if (r.count() != c->sides_.size()) return fail("damaged (sides)");
    for (Side& s : c->sides_) {
        s.name = r.str();
        s.gold = r.i32();
        s.alive = r.b();
        s.human = r.b();
        const uint64_t d = r.u();
        s.difficulty = d == 0 ? Difficulty::Easy : d == 2 ? Difficulty::Normal : Difficulty::Hard;
        s.deserted = r.i32();
    }
    if (r.count() != c->cities_.size()) return fail(redrawn ? otherMap : "damaged (cities)");
    for (CityState& cs : c->cities_) {
        const CityState drawn = cs;  // (its cell and its harbour as the island now has them)
        cs.owner = r.u8();
        cs.defense = r.i32();
        cs.income = r.i32();
        cs.options.resize(r.count());
        for (Option& o : cs.options) {
            // What a town offers is what this build offers: a levy of fliers not yet raised is of their ground stand-ins
            // while fliers are out (units.h fielded; same strength, so the same price). The fliers a save's armies
            // already have keep their wings and fight with them (readArmy): they are the player's men, and a stack of
            // wings alone may stand over water or a peak where no walker could be put.
            o.type = fielded(r.type());
            o.days = r.i32();
            o.cost = r.i32();
            o.left = r.i32();
        }
        cs.producing = r.i32();
        cs.progress = r.i32();
        cs.cx = r.i32();
        cs.cy = r.i32();
        cs.vectorTo = r.i32();
        cs.port = r.b();
        cs.hx = r.i32();
        cs.hy = r.i32();
        cs.boatDays = r.i32();
        cs.banner = r.u8();
        cs.bannerProgress = r.i32();
        if (redrawn) {
            // A town is where it is drawn. One that has moved to another cell is another map; its harbour is today's.
            if (cs.cx != drawn.cx || cs.cy != drawn.cy) return fail(otherMap);
            cs.port = drawn.port;
            cs.hx = drawn.hx;
            cs.hy = drawn.hy;
        }
    }
    c->stacks_.resize(r.count());
    for (Stack& s : c->stacks_) {
        s.id = r.u32();
        s.owner = r.u8();
        s.cx = r.i32();
        s.cy = r.i32();
        s.armies.resize(r.count());
        for (Army& a : s.armies) a = readArmy(r, !before);
        s.path.resize(r.count());
        for (auto& p : s.path) {
            p.first = r.i32();
            p.second = r.i32();
        }
        s.progress = r.i32();
        s.garrison = r.b();
        s.boat = r.u32();
        s.hx = r.i32();
        s.hy = r.i32();
        s.px = r.i32();
        s.py = r.i32();
    }
    c->fights_.resize(r.count());
    for (Fight& f : c->fights_) {
        f.attacker = r.u8();
        f.defender = r.u8();
        f.city = r.i32();
        f.day = r.u32();
    }
    c->armiesRaised_.resize(r.count());
    for (int32_t& n : c->armiesRaised_) n = r.i32();
    c->transits_.resize(r.count());
    for (Transit& t : c->transits_) {
        t.owner = r.u8();
        t.from = r.i32();
        t.to = r.i32();
        t.arriveDay = r.u32();
        t.army = readArmy(r, !before);
    }
    if (r.count() != c->sites_.size()) return fail(redrawn ? otherMap : "damaged (sites)");
    for (SiteState& s : c->sites_) {
        s.searched = r.b();
        s.guardian = r.i32();
        s.bit = r.u8();
        s.gifted = r.b();
    }
    c->loot_.resize(r.count());
    for (Loot& l : c->loot_) {
        l.cx = r.i32();
        l.cy = r.i32();
        l.artifact = r.u8();
    }
    c->deeds_.resize(r.count());
    for (Deed& d : c->deeds_) {
        d.day = r.u32();
        d.side = r.u8();
        d.text = r.str();
    }
    if (r.count() != c->offers_.size()) return fail("damaged (offers)");
    for (Offer& o : c->offers_) {
        o.open = r.b();
        o.city = r.i32();
        o.price = r.i32();
        o.name = r.str();
        o.companion = r.type(true);
        if (static_cast<uint64_t>(o.companion) == kNoCompanionCode) o.companion = UnitType::Count;  // none (Conquest::kNoCompanionCode)
        else o.companion = fielded(o.companion);  // (a hero for hire's companion is on offer, as a town's levy)
        o.companions = r.i32();
    }
    if (r.count() != c->artifactFound_.size()) return fail("damaged (artifacts)");
    for (uint8_t& f : c->artifactFound_) f = r.u8();
    c->heroesHired_ = r.i32();
    c->boats_.resize(r.count());
    for (Boat& b : c->boats_) {
        b.id = r.u32();
        b.owner = r.u8();
        b.name = r.str();
        b.cx = r.i32();
        b.cy = r.i32();
        b.port = r.i32();
        b.stack = r.u32();
    }
    c->boatsBuilt_.resize(r.count());
    for (int32_t& n : c->boatsBuilt_) n = r.i32();
    c->voyages_ = r.i32();
    c->gateHp_.resize(r.count());
    for (int32_t& g : c->gateHp_) g = r.i32();
    c->gatePin_.resize(r.count());
    for (int32_t& g : c->gatePin_) g = r.i32();
    if (r.count() != c->hexes_.size()) return fail(redrawn ? otherMap : "damaged (land)");
    for (Hex& h : c->hexes_) {
        h.owner = r.u8();
        h.claim = r.i32();
    }
    if (format >= kFormatBeforeOption) {
        Conquest::SavedFire& fire = c->fireSaved_;
        fire.pools.resize(r.count());
        for (FirePool& f : fire.pools) {
            f.id = r.u32();
            const uint64_t source = r.u();
            if (source > static_cast<uint64_t>(FirePool::Source::Arrow)) return fail("damaged (fire)");
            f.source = static_cast<FirePool::Source>(source);
            f.owner = r.u8();
            f.at.x.raw = r.i();
            f.at.y.raw = r.i();
            f.at.z.raw = r.i();
            f.lit = r.i32();
            f.ends = r.i32();
            f.burn = r.i32();
            f.burnTicks = r.i32();
            f.start.raw = r.i();
            for (Fixed& v : f.reach) v.raw = r.i();
            for (int32_t& v : f.grow) v = r.i32();
            f.seed = r.u32();
            for (size_t k = 0; k < f.reached.size(); k += 4) {
                const uint64_t b = r.u();
                for (size_t j = 0; j < 4 && k + j < f.reached.size(); ++j) f.reached[k + j] = static_cast<uint8_t>((b >> (2 * j)) & 3);
            }
        }
        fire.cells.resize(r.count());
        for (FireCell& fc : fire.cells) {
            fc.x = r.i32();
            fc.y = r.i32();
            fc.lit = r.i32();
            fc.out = r.i32();
            fc.pool = r.u32();
            fc.again = r.b();
        }
        for (size_t runs = r.count(); runs > 0 && r.ok(); --runs) {
            const int32_t x = r.i32(), y = r.i32();
            const uint64_t n = r.u();
            if (n > World::kBurntMost || fire.burnt.size() + n > World::kBurntMost + World::kBurntMost / 10) return fail("damaged (fire)");
            for (uint64_t k = 0; k < n; ++k) fire.burnt.push_back({x + static_cast<int32_t>(k), y, BurntCell::kLongAgo});
        }
        fire.scenery.resize(r.count());
        for (SceneryFire& sf : fire.scenery) {
            sf.obstacle = r.u32();
            const uint64_t state = r.u();
            if (state > static_cast<uint64_t>(SceneryFire::State::Gone)) return fail("damaged (fire)");
            sf.state = static_cast<SceneryFire::State>(state);
            sf.lit = r.i32();
            sf.falls = r.i32();
            sf.out = r.i32();
            sf.dir.x.raw = r.i();
            sf.dir.y.raw = r.i();
            sf.rekindled = r.b();
            if (format < kFormatBeforeDead) {
                sf.stage = SceneryFire::kUnposed;
                continue;
            }
            sf.tipFrom.raw = r.i();
            sf.lean.raw = r.i();
            for (Vec3* v : {&sf.landTop, &sf.foot, &sf.top}) v->x.raw = r.i(), v->y.raw = r.i(), v->z.raw = r.i();
            sf.lands = r.i32();
            sf.settles = r.i32();
            sf.leansOn = r.i32();
            const uint64_t stage = r.u();
            if (stage > 2) return fail("damaged (fire)");
            sf.stage = static_cast<uint8_t>(stage);
        }
    }
    {
        std::vector<Army*> all;
        for (Stack& s : c->stacks_)
            for (Army& a : s.armies) all.push_back(&a);
        for (Transit& t : c->transits_) all.push_back(&t.army);
        if (format >= kFormatBeforeFall) {  // (layout 10 and after)
            // (Each list in the order it was written: the squads' own.)
            size_t at = 0;
            for (size_t n = r.count(); n > 0 && r.ok(); --n) {
                const uint32_t id = r.u32();
                while (at < all.size() && all[at]->id != id) ++at;
                if (at >= all.size() || !fireOption(all[at]->type)) return fail("damaged (the fire option)");
                all[at]->fire = true;
            }
            at = 0;
            size_t man = 0;
            for (size_t n = r.count(); n > 0 && r.ok(); --n) {
                const uint32_t id = r.u32();
                const int32_t left = r.i32();
                Man* found = nullptr;
                while (at < all.size() && !found) {
                    if (man >= all[at]->men.size()) {
                        ++at, man = 0;
                        continue;
                    }
                    if (all[at]->men[man].id == id) found = &all[at]->men[man];
                    ++man;
                }
                if (!found || left < 0 || left > kFireArrows) return fail("damaged (the fire option)");
                found->arrows = left;
            }
            for (size_t n = r.count(); n > 0 && r.ok(); --n) {
                const uint64_t city = r.u();
                if (city >= c->cities_.size()) return fail("damaged (the fire option)");
                c->cities_[static_cast<size_t>(city)].fire = true;
            }
        } else {
            for (Army* a : all) a->fire = fireOption(a->type);  // (as they were raised: every one of them with fire)
        }
    }
    if (format > kFormatBeforeDead) {
        c->fields_.resize(r.count());
        for (Field& f : c->fields_) {
            f.id = r.u32();
            f.x = r.i32();
            f.y = r.i32();
            f.last = r.u32();
            if (format < kFormatFog) r.i32();  // (how far their one digging had got: begun again)
            f.stack = r.u32();
            f.woke = r.b();
            f.told = r.b();
            f.sides = r.u8();
            f.lord = r.str();
            f.lie.resize(r.count());
            for (Fallen& d : f.lie) {
                d.man = r.u32();
                d.owner = r.u8();
                d.type = r.type();
                d.rank = r.i32();
                d.x = r.i32();
                d.y = r.i32();
                if (format >= kFormatFog) d.by = r.u32(), d.dug = r.i32(), d.wait = r.i32(), d.gx = r.i32(), d.gy = r.i32();
                if (format >= kFormatHeads) d.blown = r.b(), d.lost = r.b();
            }
        }
        for (size_t n = r.count(); n > 0 && r.ok(); --n) {
            const uint64_t i = r.u();
            if (i >= c->stacks_.size()) return fail("damaged (the dead)");
            c->stacks_[static_cast<size_t>(i)].field = r.u32();
            c->stacks_[static_cast<size_t>(i)].burying = r.u32();
            if (format >= kFormatFog) c->stacks_[static_cast<size_t>(i)].interred = r.b();
            else c->stacks_[static_cast<size_t>(i)].burying = 0;  // (told again: whom they were at is not known)
        }
        if (format >= kFormatFog) {
            c->mounds_.resize(r.count());
            for (Mound& m : c->mounds_) {
                m.man = r.u32(), m.x = r.i32(), m.y = r.i32();
                if (format >= kFormatSouls) m.at = r.u32();
            }
        }
    }
    if (format >= kFormatWild) {
        for (Side& s : c->sides_) {
            s.seat = r.i32();
            s.peace = r.u32();
            if (s.seat < -1 || s.seat >= static_cast<int32_t>(c->cities_.size())) return fail("damaged (the seats)");
        }
        c->places_.resize(r.count());
        for (Place& p : c->places_) {
            const uint64_t kind = r.u();
            if (kind >= static_cast<uint64_t>(kPlaceKinds)) return fail("damaged (the wild)");
            p.kind = static_cast<Place::Kind>(kind);
            p.x = r.i32();
            p.y = r.i32();
            p.gold = r.i32();
            p.stack = r.u32();
            p.found = r.u8();
            p.taken = r.b();
            p.holder = r.u8();
            p.hold = r.i32();
            p.dry = r.u32();
            if (p.kind == Place::Kind::Ruin) {
                p.site = r.i32();
                p.wave = r.u8();
                if (p.site < 0 || p.site >= static_cast<int32_t>(c->sites_.size())) return fail("damaged (the wild)");
            }
        }
        for (size_t n = r.count(); n > 0 && r.ok(); --n) {
            const uint64_t i = r.u(), wild = r.u();
            if (i >= c->stacks_.size() || wild > 2) return fail("damaged (the wild)");
            Stack& s = c->stacks_[static_cast<size_t>(i)];
            s.wild = static_cast<Stack::Wild>(wild);
            s.wx = r.i32();
            s.wy = r.i32();
            s.until = r.u32();
        }
    }
    if (format >= kFormatBlast) {
        Conquest::SavedFire& land = c->fireSaved_;
        land.craters.resize(r.count());
        for (Crater& k : land.craters) {
            k.at.x.raw = r.i();
            k.at.y.raw = r.i();
            k.reach.raw = r.i();
            k.depth.raw = r.i();
            k.tick = r.i32();
            if (k.reach < Fixed::one() || k.reach > Fixed::fromInt(64)) return fail("damaged (the land)");
        }
        if (land.craters.size() > World::kCratersMost) return fail("damaged (the land)");
        for (size_t n = r.count(); n > 0 && r.ok(); --n) {
            const uint64_t i = r.u();
            if (i >= land.scenery.size()) return fail("damaged (the land)");
            land.scenery[static_cast<size_t>(i)].blown = true;
        }
    }
    if (format >= kFormatFog)
        for (size_t side = 0; side < c->sides_.size() && side < c->seen_.size(); ++side) {
            constexpr size_t kAll = static_cast<size_t>(kSightCols * kSightRows);
            const size_t runs = r.count();
            bool known = false;
            for (size_t k = 0; k < runs && r.ok(); ++k, known = !known) {
                const uint64_t n = r.u();
                if (n > kAll - c->seen_[side].size()) return fail("damaged (the fog)");
                c->seen_[side].insert(c->seen_[side].end(), static_cast<size_t>(n), known ? Sight::Known : Sight::Dark);
            }
            if (runs && c->seen_[side].size() != kAll) return fail("damaged (the fog)");
        }
    if (format >= kFormatTombs) {
        for (Place& p : c->places_)
            if (p.kind == Place::Kind::Ruin) p.open = r.u32(), p.glow = r.u32(), p.light = r.u32(), p.opener = r.u8();
        std::map<uint32_t, uint8_t> posts;
        for (size_t n = r.count(); n > 0 && r.ok(); --n) {
            const uint32_t id = r.u32();
            posts[id] = r.u8();
        }
        for (Stack& s : c->stacks_)
            for (Army& a : s.armies)
                for (Man& m : a.men)
                    if (const auto at = posts.find(m.id); at != posts.end()) {
                        if (!postIs(at->second)) return fail("damaged (the ruins)");
                        m.post = at->second;
                    }
        for (size_t n = r.count(); n > 0 && r.ok(); --n) {
            const uint64_t i = r.u(), answer = r.u();
            if (i >= c->stacks_.size() || answer > 3) return fail("damaged (the garrisons)");
            Stack& s = c->stacks_[static_cast<size_t>(i)];
            s.answer = static_cast<Stack::Answer>(answer);
            s.shotX = r.i32(), s.shotY = r.i32();
            s.shotTick = r.u32(), s.answerTick = r.u32();
        }
    } else {
        for (Place& p : c->places_) {
            if (p.kind != Place::Kind::Ruin || p.wave == 0) continue;
            const int32_t g = c->sites_[static_cast<size_t>(p.site)].guardian, waves = ruinWaves(g), had = g < 2 ? 1 : waves;
            const bool last = p.wave >= had;
            p.wave = static_cast<uint8_t>(last ? waves : waves - 1);
            if (last) p.open = 1, p.glow = p.stack ? 0 : std::max(1u, c->tick_);
        }
    }
    c->ports_.clear();
    if (format >= kFormatPorts) {
        c->ports_.resize(r.count());
        for (Port& p : c->ports_) {
            p.side = r.u8();
            p.cx = r.i32(), p.cy = r.i32();
            p.bx = r.i32(), p.by = r.i32();
            p.x = r.i32(), p.y = r.i32();
            p.ox = r.i32(), p.oy = r.i32();
            p.length = r.i32();
            p.left = r.b();
            if (p.side >= c->sides_.size() || p.x < 0 || p.y < 0 || p.x >= Continent::kWidth * 1000 || p.y >= Continent::kHeight * 1000 || std::abs(p.ox) > 1000 || std::abs(p.oy) > 1000 || p.length < 1 || p.length > 100)
                return fail("damaged (the ports)");
        }
    }
    for (CityState& cs : c->cities_) {
        cs.frozen = format >= kFormatFrost ? r.b() : cs.owner == kNeutral;
        cs.blessing = format >= kFormatFrost ? r.i32() : 0;
        cs.thawed = format >= kFormatFrost ? r.u32() : 0;
    }
    if (format >= kFormatFrost)
        for (Stack& s : c->stacks_)
            if (s.garrison) s.wx = r.i32(), s.wy = r.i32();
    c->landBanners_.clear();
    if (format >= kFormatBanners) {
        c->landBanners_.resize(r.count());
        for (LandBanner& b : c->landBanners_) {
            b.id = r.u32(), b.owner = r.u8(), b.x = r.i32(), b.y = r.i32(), b.up = r.i32();
            if (b.owner >= c->sides_.size() || b.x < 0 || b.y < 0 || b.x >= Continent::kWidth * 1000 || b.y >= Continent::kHeight * 1000 || b.up < 0 || b.up > kBannerWork) return fail("damaged (the banners)");
        }
    }
    if (format >= kFormatHire)
        for (Offer& o : c->offers_) {
            o.rank = r.i32();
            if (o.rank < 0 || o.rank > 8) return fail("damaged (offers)");
        }
    c->returns_.clear();
    if (format >= kFormatTrees) {
        for (size_t i = 0; i < c->cities_.size(); ++i) {
            CityState& cs = c->cities_[i];
            const int32_t houses = static_cast<int32_t>(c->continent_.cities()[i].castle.houses.size());
            cs.buildings.resize(r.count());
            for (Building& b : cs.buildings) {
                b.house = r.i32();
                const uint8_t trade = r.u8();
                b.branch = r.u8(), b.step = r.u8(), b.next = r.u8(), b.working = r.b(), b.made = r.b(), b.spent = r.b();
                b.work = r.i32(), b.paidTrade = r.i32(), b.paidBranch = r.i32(), b.rent = r.i32();
                if (trade == 0 || trade >= kTrades || b.house < -1 || b.house >= houses) return fail("damaged (the buildings)");
                b.trade = static_cast<Trade>(trade);
                if (b.branch > branchesOf(b.trade) || b.next > branchesOf(b.trade) || b.step > 2 || (b.step > 0) != (b.branch > 0) || b.work < 0 ||
                    (b.working && b.made && (b.next == 0 || b.step > 1)))
                    return fail("damaged (the buildings)");
            }
        }
        for (Stack& s : c->stacks_)
            for (Army& a : s.armies) a.drill = static_cast<uint16_t>(r.u32() & kDrillAll);
        for (Transit& t : c->transits_) t.army.drill = static_cast<uint16_t>(r.u32() & kDrillAll);
        c->returns_.resize(r.count());
        for (Return& x : c->returns_) {
            x.side = r.u8(), x.day = r.u32(), x.rank = r.i32(), x.kills = r.i32(), x.blessings = r.i32(), x.name = r.str();
            if (x.side >= c->sides_.size()) return fail("damaged (the heroes)");
        }
    } else {
        c->initTrees();  // (a war from before the trees: a workshop for each kind a town trains)
    }
    r.u();  // (the saving build's checksum of the Conquest: see below)
    if (!r.ok() || !r.done()) return fail("damaged (cut short)");
    if (redrawn) c->settleOnRedrawnLand();
    c->freshWorld();  // as the game that saved it left its world (Conquest::reseatAll)
    // The bytes' seal has vouched for them: the save is whole. Its last number is the saving build's checksum of the
    // Conquest, which is of more than the save keeps: every cell of the land and the whole world as that build's rules
    // stood it up. It was asked to match, and a save was refused as "damaged" when it did not: so every save in a
    // player's slots was lost to the next build that drew one cell of the island otherwise or hashed one more thing of
    // a man (a save of the live build of 15 November, 6250d6a, was refused by the build of that afternoon: one
    // cell west of Oakhaven Ford had become a wood, if nothing else). A build cannot know another build's sum. That this build restores what it saves is
    // the tests' to hold (tests/test_conquest_save.cpp: the loaded Conquest's checksum is the saved one's, and they
    // carry on alike), not a reason to turn a player's game away.
    return c;
}

// A save of an earlier drawing of the island, put on the land as it is now. What a save keeps of the land is where
// things stand on it, and only that is touched: every man is stood afresh at his stack's place, as men newly come
// (Conquest::seat: where he stood may now be a river's bed, a ditch or a wall); orders waiting behind a man's own,
// which were to places on the old land, are dropped; a stack whose cell no longer takes it stands in the nearest that
// does; and a march is over where it had got to (its way was found on the old land: the player sends it on, and a
// computer lord's next look does). Towns, gold, armies, the lands held and the day are as saved. Integers, the stacks
// in their order.
void Conquest::settleOnRedrawnLand() {
    for (Stack& s : stacks_) {
        for (Army& a : s.armies)
            for (Man& m : a.men) {
                m.placed = false;
                m.queue.clear();
            }
        if (s.boat || s.armies.empty()) continue;
        if (!passable(s, s.cx, s.cy)) {
            bool found = false;
            for (int32_t ring = 1; ring <= 8 && !found; ++ring)
                for (int32_t dy = -ring; dy <= ring && !found; ++dy)
                    for (int32_t dx = -ring; dx <= ring && !found; ++dx) {
                        if (std::max(std::abs(dx), std::abs(dy)) != ring || !passable(s, s.cx + dx, s.cy + dy)) continue;
                        s.cx += dx;
                        s.cy += dy;
                        found = true;
                    }
        }
        s.path.clear();
        s.progress = 0;
        anchorOf(s.cx, s.cy, s.px, s.py);
    }
}

}  // namespace illyria::sim
