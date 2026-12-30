// Path signal engine. Pure logic on the game's own memory layout, no Windows calls,
// so tests/sim.cpp can run it on Linux with a made-up network.
#pragma once
#include <cstdint>
#include <cstddef>
#include <unordered_map>
#include <vector>

namespace ss {

typedef unsigned char *P; // raw game object

template <class T> inline T &at(P p, size_t off) { return *reinterpret_cast<T *>(p + off); }

struct Vec { // std::vector of the game's compiler
    P *b, *e, *cap;
    int size() const { return int(e - b); }
    P operator[](int i) const { return b[i]; }
};
inline Vec &vec(P p, size_t off) { return at<Vec>(p, off); }

struct Hooks { // game functions the engine needs; the test supplies its own
    bool (*isMetro)(P train);
    void (*calcRoute)(P train);
    void (*reservePlatform)(P train);
};

enum Why { FREE, OCCUPIED, RESERVED, SWITCH, ONCOMING };

struct Reservation {
    P train;
    std::vector<P> frags, to; // pieces, and the hub each one leads to
    P platform = nullptr; // station track behind the last piece; the game keeps it out of the route
};

struct Wait {
    double gs = 0;      // game seconds held so far
    bool atEnd = false, reported = false, gaveUp = false;
    int why = 0;
    uint64_t frame = ~0ull;
};

struct Stats {
    uint64_t granted = 0, refused[5] = {}, gaveUp = 0, freeRun = 0, skippedSignals = 0;
};

struct Engine {
    Hooks hooks{};
    Vec *vehicles = nullptr; // the game's list of all vehicles
    uint64_t frame = 1;
    float gs = 0;            // game seconds of this frame
    Stats stats;
    std::vector<Reservation> res;
    std::unordered_map<P, Wait> waits;
    void (*onLongWait)(P train, P blocker, int why) = nullptr;
    void (*onGrant)(P train, const std::vector<P> &frags, bool atSignal, bool departing) = nullptr;
    void (*onGaveUp)(P train, P blocker, int why) = nullptr;

    void clear();
    int warmup = 0;
    void newFrame(float gameSeconds);
    bool mayPass(P train);           // replaces the game's own check
    void lamps(Vec &signals);        // writes the lamp bytes the patched renderer reads
    bool holdsPlatform(const Reservation &r) const;
    int reservedAhead(const Reservation &r, int &from) const; // count of pieces still reserved ahead

private:
    struct Plan {
        std::vector<P> frags, to, crossings, hubs;
        std::vector<float> hubDist; // metres from the train's head
        P platform = nullptr;
        int endNode = 0;
        bool endSignal = false, anySignal = false;
    };
    Plan plan(P t, int i, bool firstSignalOnly, int after = 0);
    P conflict(P t, const Plan &p, int &why, bool between);
    bool canBePassed(P t, const Plan &p);
    P oncoming(P t, const Plan &p);
    bool alive(P t);
    Reservation *find(P t);
    void drop(P t);
    uint64_t aliveFrame = 0;
    std::unordered_map<P, char> aliveSet;
};

// Lamp bytes: unused padding in the signal object, 0 red, 2 green.
constexpr size_t LAMP_A = 0x1ae, LAMP_B = 0x1af;

bool facing(P signal, P hub, P from); // does this signal control a train that comes from `from`?
bool isPathSignal(P signal);          // the one that can be passed from behind
float trainLength(P train);

} // namespace ss
