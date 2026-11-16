// The tactics lab's runner (game/include/illyria/game/lab.h; docs/BALANCE.md, "The tactics lab"): every scenario of the
// game's table (game/src/lab/*.cpp) fought over N seeds, both ways round, one CSV row a fight.
//   illyria_tacticslab [--seeds N] [--out DIR] [--threads N] [--list] [group | group/scenario ...]
//   illyria_tacticslab --trace group/scenario [seed] [swapped] [ticks]   one fight, every man once a second or every so many ticks (nothing written)
//   illyria_tacticslab --bench N           the cost of a tick in a melee of N light foot a side (CPU ms a tick)
//   illyria_tacticslab --arrows [--seeds N] group | group/scenario ...   each side's arrows over the fights: loosed, that wounded
//                                          a foe, that struck a man of its own (wounded or on his shield), and bowman-seconds
//                                          held for friends in the way (docs/BALANCE.md, "Bowmen hold for friends")
// Writes, for each group fought, into DIR (default: the working directory):
//   <group>.csv         group,scenario,side_a,side_b,seed,swapped,winner,a_start,a_left,b_start,b_left,seconds
//   <group>.detail.csv  group,scenario,seed,swapped,contact_s,a_striking,b_striking,a_shape_m,b_shape_m,a_shape_s,b_shape_s,a_aside,b_aside
//   <group>.meta.csv    scenario,expect,note,shows   (the row "*": the group's own: matrix or list, and its title and note)
// and DIR/index.json, the groups whose CSVs are in DIR (whoever wrote them), which tools/audit/tactics.html reads.
// `winner` is a, b or draw: a side wins when the other has no man standing (dead or broken); a fight not decided in the
// scenario's time is a draw. `swapped`: 0, side A is player 0 (raised first); 1, player 1. On open level ground A stands at
// each end in turn (odd seeds the near end, even the far).
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "lab.h"

namespace {

// A CSV field: quoted when it must be.
std::string field(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

std::string jsonString(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

}  // namespace

int main(int argc, char** argv) {
    int seeds = 40;
    unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    std::string out = ".";
    bool list = false, trace = false, arrows = false;
    std::string spread;
    int bench = 0;
    std::vector<std::string> wanted;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--seeds" && i + 1 < argc) seeds = std::max(1, std::atoi(argv[++i]));
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--threads" && i + 1 < argc) threads = static_cast<unsigned>(std::max(1, std::atoi(argv[++i])));
        else if (a == "--list") list = true;
        else if (a == "--spread" && i + 1 < argc) spread = argv[++i];
        else if (a == "--trace") trace = true;
        else if (a == "--arrows") arrows = true;
        else if (a == "--bench" && i + 1 < argc) bench = std::max(12, std::atoi(argv[++i]));
        else wanted.push_back(a);
    }
    // The game's table (game/src/lab), and any group a tool file still adds its own way.
    lab::Lab all = lab::table();
    for (const auto& fill : lab::registry()) fill(all);
    if (bench > 0) {
        // The cost of a tick in a melee: `bench` light foot a side in squads of 12 in two ranks, abreast, marching on each
        // other; the ticks from the first blow for 20 s, timed (process CPU time: other programs' load does not count).
        lab::Scenario s;
        s.name = "bench";
        s.a = lab::side("A", {}), s.b = lab::side("B", {});
        const int squads = std::max(1, bench / 12);
        for (int k = 0; k < squads; ++k) {
            const double x = (k - (squads - 1) / 2.0) * 12.6;
            s.a.squads.push_back(lab::squad(lab::UnitType::LightInfantry, 12, lab::Formation::DoubleLine, x, 0, {lab::advance(x, 15)}));
            s.b.squads.push_back(lab::squad(lab::UnitType::LightInfantry, 12, lab::Formation::DoubleLine, -x, 0, {lab::advance(-x, 15)}));
        }
        lab::World w(lab::Fight::config(s, 1));
        lab::Fight f(s, w, 1);
        int contact = -1, timed = 0;
        std::clock_t spent = 0;
        for (int t = 0; t < 60 * lab::kTicksPerSecond && timed < 20 * lab::kTicksPerSecond; ++t) {
            const std::vector<lab::Command> now = f.orders();
            const std::clock_t t0 = std::clock();
            w.step(now);
            const std::clock_t t1 = std::clock();
            f.stepped();
            if (contact < 0)
                for (const lab::Unit& u : w.units())
                    if (u.alive() && u.engaged) { contact = t; break; }
            if (contact >= 0) spent += t1 - t0, ++timed;
        }
        int alive = 0;
        for (const lab::Unit& u : w.units()) alive += u.alive();
        std::printf("%d a side (%d squads of 12): %.3f ms a tick over %d ticks of the melee (%.2f us a man a tick); %d of %d alive at the end; checksum %016llx\n", squads * 12,
                    squads, 1000.0 * static_cast<double>(spent) / CLOCKS_PER_SEC / std::max(1, timed), timed,
                    1e6 * static_cast<double>(spent) / CLOCKS_PER_SEC / std::max(1, timed) / (squads * 24), alive, squads * 24, static_cast<unsigned long long>(w.checksum()));
        return 0;
    }
    if (!spread.empty()) {
        // What the game shows a player beside his own result (lab.h, Spread): every drill's scenario and the one it is
        // measured beside, `seeds` seeds both ways round, written as the rows of game/src/lab_spread.inc:
        //     illyria_tacticslab --spread game/src/lab_spread.inc
        std::vector<std::pair<std::string, std::string>> names;
        for (const lab::Drill& d : lab::drills())
            for (const auto& name : {std::pair{d.group, d.scenario}, std::pair{d.refGroup, d.refScenario}})
                if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        std::FILE* f = std::fopen(spread.c_str(), "w");
        if (!f) {
            std::fprintf(stderr, "cannot write %s\n", spread.c_str());
            return 1;
        }
        std::fprintf(f, "// Written by `illyria_tacticslab --spread game/src/lab_spread.inc` (%d seeds, both seats): do not edit.\n", seeds);
        std::fprintf(f, "// group, scenario, fights, A won, B won, drawn, A's margin in men (quartiles), median men left A and B, median seconds\n");
        int missing = 0;
        for (const auto& [group, name] : names) {
            const lab::Scenario* sc = all.find(group, name);
            if (sc == nullptr) {
                std::fprintf(stderr, "no such scenario: %s/%s\n", group.c_str(), name.c_str());
                ++missing;
                continue;
            }
            std::vector<lab::Result> results(static_cast<size_t>(seeds) * 2);
            std::atomic<size_t> next{0};
            std::vector<std::thread> pool;
            for (unsigned t = 0; t < threads; ++t)
                pool.emplace_back([&] {
                    for (size_t k; (k = next++) < results.size();) results[k] = lab::fight(*sc, k / 2 + 1, k % 2 != 0);
                });
            for (std::thread& t : pool) t.join();
            int a = 0, b = 0;
            std::vector<int> margin, aLeft, bLeft, secs;
            for (const lab::Result& r : results) {
                a += r.winner == 'a', b += r.winner == 'b';
                margin.push_back(r.aLeft - r.bLeft), aLeft.push_back(r.aLeft), bLeft.push_back(r.bLeft), secs.push_back(static_cast<int>(r.seconds + 0.5));
            }
            const auto at = [](std::vector<int>& v, int quarter) {
                std::sort(v.begin(), v.end());
                return v[std::min(v.size() - 1, v.size() * static_cast<size_t>(quarter) / 4)];
            };
            const int n = static_cast<int>(results.size());
            std::fprintf(f, "{%s, %s, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d},\n", jsonString(group).c_str(), jsonString(name).c_str(), n, a, b, n - a - b, at(margin, 1),
                         at(margin, 2), at(margin, 3), at(aLeft, 2), at(bLeft, 2), at(secs, 2));
            std::printf("%-22s %-58s A %2d B %2d of %d, margin %+d / %+d / %+d\n", group.c_str(), name.c_str(), a, b, n, at(margin, 1), at(margin, 2), at(margin, 3));
        }
        std::fclose(f);
        return missing ? 1 : 0;
    }
    if (arrows) {
        for (const lab::Group& g : all.groups)
            for (const lab::Scenario& s : g.scenarios) {
                bool want = wanted.empty();
                for (const std::string& w : wanted) want = want || w == g.name || w == g.name + "/" + s.name;
                if (!want) continue;
                // By side, A then B: arrows loosed, that wounded a foe, that struck a man of its own, bowman-ticks held.
                long loosed[2] = {}, foe[2] = {}, own[2] = {}, held[2] = {};
                int won[2] = {};
                for (int seed = 1; seed <= seeds; ++seed)
                    for (const bool swapped : {false, true}) {
                        std::map<lab::EntityId, lab::PlayerId> owner;
                        const lab::Result r = lab::fight(s, static_cast<uint64_t>(seed), swapped, [&](const lab::World& w, int, lab::PlayerId a) {
                            const auto sideOf = [&](lab::PlayerId p) { return p == a ? 0 : 1; };
                            for (const lab::Projectile& p : w.projectiles())
                                if (p.kind == lab::ProjectileKind::Arrow && !p.thrown && owner.emplace(p.id, p.owner).second) ++loosed[sideOf(p.owner)];
                            for (const lab::ImpactEvent& e : w.impacts()) {
                                if ((e.kind != lab::ImpactEvent::Kind::Hit && e.kind != lab::ImpactEvent::Kind::Blocked) || e.hitUnit == lab::kNoEntity) continue;
                                const auto it = owner.find(e.projectile);
                                if (it == owner.end()) continue;
                                const bool mine = w.units()[e.hitUnit - 1].owner == it->second;
                                if (mine) ++own[sideOf(it->second)];
                                else if (e.kind == lab::ImpactEvent::Kind::Hit) ++foe[sideOf(it->second)];
                            }
                            for (const lab::Unit& u : w.units()) held[sideOf(u.owner)] += u.alive() && u.heldFor > 0 && u.heldTick + 1 >= w.tick();
                        });
                        won[0] += r.winner == 'a', won[1] += r.winner == 'b';
                    }
                const double tps = lab::kTicksPerSecond, fights = seeds * 2;
                std::printf("%s/%s\n  of %d fights A won %d, B %d. A fight: arrows loosed A %.1f B %.1f; struck a foe A %.1f B %.1f; struck their own A %.1f B %.1f; "
                            "bowman-seconds held A %.1f B %.1f\n",
                            g.name.c_str(), s.name.c_str(), seeds * 2, won[0], won[1], loosed[0] / fights, loosed[1] / fights, foe[0] / fights, foe[1] / fights, own[0] / fights,
                            own[1] / fights, held[0] / tps / fights, held[1] / tps / fights);
            }
        return 0;
    }
    if (trace) {
        // One fight, told: each second every man's side, place, hit points, nerve and what he is at.
        const int seed = wanted.size() > 1 ? std::atoi(wanted[1].c_str()) : 1;
        const bool swapped = wanted.size() > 2 && std::atoi(wanted[2].c_str()) != 0;
        const int every = wanted.size() > 3 ? std::max(1, std::atoi(wanted[3].c_str())) : lab::kTicksPerSecond;  // (ticks between lines)
        for (const lab::Group& g : all.groups)
            for (const lab::Scenario& s : g.scenarios) {
                if (wanted.empty() || wanted[0] != g.name + "/" + s.name) continue;
                const lab::Result r = lab::fight(s, static_cast<uint64_t>(seed), swapped, [every](const lab::World& w, int tick, lab::PlayerId a) {
                    if (tick % every != 0) return;
                    if (every == lab::kTicksPerSecond) std::printf("t=%3d s\n", tick / lab::kTicksPerSecond);
                    else std::printf("t=%3d s (tick %d)\n", tick / lab::kTicksPerSecond, tick);
                    for (const lab::Unit& u : w.units())
                        std::printf("   %c%-2u (%6.1f,%6.1f) face (%5.2f,%5.2f) hp %3d nerve %4d %s%s%s%s formed %d ranked %d backed %d disorder %d foe %u\n", u.owner == a ? 'A' : 'B', u.id,
                                    lab::D(u.pos.x), lab::D(u.pos.y), lab::D(u.facing.x), lab::D(u.facing.y), u.hp, u.morale, !u.alive() ? "dead " : "", u.routed ? "broken " : "",
                                    u.engaged ? "striking " : "", u.hold ? "hold " : "", static_cast<int>(w.formed(u)), u.ranked, u.backed, u.disorder, u.foe);
                });
                std::printf("%s: winner %c, A %d of %d left, B %d of %d, %.1f s\n", s.name.c_str(), r.winner, r.aLeft, r.aStart, r.bLeft, r.bStart, r.seconds);
                return 0;
            }
        std::fprintf(stderr, "no such scenario (illyria_tacticslab --list)\n");
        return 1;
    }
    if (list) {
        for (const lab::Group& g : all.groups) {
            std::printf("%s  (%zu)  %s\n", g.name.c_str(), g.scenarios.size(), g.title.c_str());
            for (const lab::Scenario& s : g.scenarios) std::printf("    %s/%s\n", g.name.c_str(), s.name.c_str());
        }
        return 0;
    }
    const auto asked = [&](const lab::Group& g, const lab::Scenario& s) {
        if (wanted.empty()) return lab::offered(s);  // (a flier's fight only by name while fliers are out: units.h kFliersInPlay)
        for (const std::string& w : wanted)
            if (w == g.name || w == g.name + "/" + s.name) return true;
        return false;
    };
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    int fought = 0;
    for (const lab::Group& g : all.groups) {
        std::vector<const lab::Scenario*> run;
        for (const lab::Scenario& s : g.scenarios)
            if (asked(g, s)) run.push_back(&s);
        if (run.empty()) continue;
        // Every fight is its own World: fought on all cores, written in order.
        const size_t per = static_cast<size_t>(seeds) * 2, total = run.size() * per;
        std::vector<lab::Result> results(total);
        std::atomic<size_t> next{0};
        std::vector<std::thread> pool;
        for (unsigned k = 0; k < std::min<size_t>(threads, total); ++k)
            pool.emplace_back([&] {
                for (size_t j = next++; j < total; j = next++)
                    results[j] = lab::fight(*run[j / per], static_cast<uint64_t>(j % per / 2 + 1), j % 2 == 1);
            });
        for (std::thread& th : pool) th.join();

        // A group fought in part keeps its other scenarios' rows as they were.
        const std::string base = out + "/" + g.name;
        const auto kept = [&](const std::string& path, size_t column, std::string& header) {
            std::vector<std::string> rows;
            if (run.size() == g.scenarios.size()) return rows;
            std::ifstream in(path);
            std::string line;
            bool first = true;
            while (std::getline(in, line)) {
                if (first) {
                    header = line, first = false;
                    continue;
                }
                bool replaced = false;
                for (const lab::Scenario* s : run) {
                    const std::string key = (column == 1 ? field(g.name) + "," : std::string()) + field(s->name) + ",";
                    replaced = replaced || line.compare(0, key.size(), key) == 0;
                }
                if (!replaced) rows.push_back(line);
            }
            return rows;
        };
        std::string unused;
        const std::vector<std::string> oldRows = kept(base + ".csv", 1, unused), oldDetail = kept(base + ".detail.csv", 1, unused),
                                       oldMeta = kept(base + ".meta.csv", 0, unused);
        std::ofstream csv(base + ".csv"), det(base + ".detail.csv"), meta(base + ".meta.csv");
        csv << "group,scenario,side_a,side_b,seed,swapped,winner,a_start,a_left,b_start,b_left,seconds\n";
        det << "group,scenario,seed,swapped,contact_s,a_striking,b_striking,a_shape_m,b_shape_m,a_shape_s,b_shape_s,a_aside,b_aside\n";
        meta << "scenario,expect,note,shows\n";
        meta << "*," << (g.matrix ? "matrix" : "list") << "," << field(g.title + (g.note.empty() ? "" : " | " + g.note)) << ",\n";
        for (const std::string& row : oldRows) csv << row << "\n";
        for (const std::string& row : oldDetail) det << row << "\n";
        for (const std::string& row : oldMeta)
            if (row.compare(0, 2, "*,") != 0) meta << row << "\n";
        char buf[512];
        std::printf("%s: %s\n", g.name.c_str(), g.title.c_str());
        for (size_t i = 0; i < run.size(); ++i) {
            const lab::Scenario& s = *run[i];
            meta << field(s.name) << "," << field(s.expect) << "," << field(s.note) << "," << field(s.shows) << "\n";
            int aWins = 0, bWins = 0, draws = 0;
            double aLeft = 0, bLeft = 0;
            for (size_t j = 0; j < per; ++j) {
                const lab::Result& r = results[i * per + j];
                aWins += r.winner == 'a', bWins += r.winner == 'b', draws += r.winner == 'd';
                aLeft += r.aLeft, bLeft += r.bLeft;
                const char* winner = r.winner == 'a' ? "a" : r.winner == 'b' ? "b" : "draw";
                std::snprintf(buf, sizeof buf, ",%zu,%d,%s,%d,%d,%d,%d,%.1f\n", j / 2 + 1, static_cast<int>(j % 2), winner, r.aStart, r.aLeft, r.bStart, r.bLeft, r.seconds);
                csv << field(g.name) << "," << field(s.name) << "," << field(s.a.label) << "," << field(s.b.label) << buf;
                std::snprintf(buf, sizeof buf, ",%zu,%d,%.1f,%.3f,%.3f,%.2f,%.2f,%.1f,%.1f,%.3f,%.3f\n", j / 2 + 1, static_cast<int>(j % 2), r.contact, r.aStriking,
                              r.bStriking, r.aShapeM, r.bShapeM, r.aShapeS, r.bShapeS, r.aAside, r.bAside);
                det << field(g.name) << "," << field(s.name) << buf;
            }
            std::printf("  %-46s  %-22s %3d  %-22s %3d  draws %2d   left %4.1f v %4.1f%s%s\n", s.name.c_str(), s.a.label.c_str(), aWins, s.b.label.c_str(), bWins, draws,
                        aLeft / static_cast<double>(per), bLeft / static_cast<double>(per), s.expect.empty() ? "" : "   expect ", s.expect.c_str());
            ++fought;
        }
    }
    if (fought == 0) {
        std::fprintf(stderr, "no such group or scenario (illyria_tacticslab --list)\n");
        return 1;
    }
    // The index: every group with a CSV in the folder, whoever fought it.
    std::vector<std::string> groups;
    for (const auto& e : std::filesystem::directory_iterator(out, ec)) {
        const std::string name = e.path().filename().string();
        if (name.size() <= 4 || name.compare(name.size() - 4, 4, ".csv") != 0) continue;
        const std::string stem = name.substr(0, name.size() - 4);
        if (stem.size() > 7 && stem.compare(stem.size() - 7, 7, ".detail") == 0) continue;
        if (stem.size() > 5 && stem.compare(stem.size() - 5, 5, ".meta") == 0) continue;
        groups.push_back(stem);
    }
    std::sort(groups.begin(), groups.end());
    std::ofstream index(out + "/index.json");
    index << "{\"groups\": [";
    for (size_t i = 0; i < groups.size(); ++i) index << (i ? ", " : "") << jsonString(groups[i]);
    index << "]}\n";
    return 0;
}
