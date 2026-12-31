// The parts of TunaReceive that need neither Windows nor a PC, checked by themselves.
//   g++ -std=c++17 tests/tuna_tests.cpp -o tuna_tests && ./tuna_tests
#include "../app/tuna/adaptive.h"
#include "../app/tuna/qr.h"

#include <cstdio>
#include <iostream>

static int s_Failed = 0;

#define CHECK(what, ok) do { const bool good = (ok); printf("%s: %s\n", good ? "ok  " : "FAIL", what); s_Failed += !good; } while (0)

struct Run {
    AdaptiveQuality q;
    int64_t now = 0;
    int last = 0;
    int changes = 0;

    Run(int kbps, bool automatic = true) : q(kbps, 60, automatic) {}
    void go(int seconds, double loss, double fps, double slow)
    {
        for (int i = 0; i < seconds; i++) {
            now += 1000;
            const int kbps = q.health(loss, fps, slow, now);
            if (kbps) {
                last = kbps;
                changes++;
            }
        }
    }
};

int main(int argc, char** argv)
{
    if (argc > 1) {
        // Prints a code, for a reader to check
        for (const auto& row : QrCode::make(argv[1])) {
            for (bool dark : row) {
                std::cout << (dark ? '1' : '0');
            }
            std::cout << "\n";
        }
        return 0;
    }

    { Run r(50000); r.go(600, 0, 60, 0); CHECK("a clean stream is left alone", r.changes == 0); }
    { Run r(50000); r.go(1, 5, 50, 0); r.go(1, 0, 60, 0); r.go(1, 5, 50, 0); CHECK("one bad second isn't enough", r.changes == 0); }
    { Run r(50000); r.go(2, 5, 50, 0); CHECK("two losing seconds lower it by a third", r.last == 33333); }
    { Run r(50000); r.go(2, 0, 60, 40); CHECK("two slow seconds lower it by a seventh", r.last == 42857); }
    { Run r(50000); r.go(300, 10, 30, 0); CHECK("never below two fifths of the setting", r.q.currentKbps() == 20000); }
    { Run r(5000); r.go(300, 10, 30, 0); CHECK("never below 3 Mbps", r.q.currentKbps() == 3000); }
    { Run r(2000); r.go(300, 10, 30, 0); CHECK("a setting under the floor isn't raised by trouble", r.q.currentKbps() == 2000); }
    { Run r(50000); r.go(2, 5, 50, 0); r.go(14, 0, 60, 0); const int before = r.changes; r.go(1, 0, 60, 0);
      CHECK("fifteen clean seconds raise it a seventh", before == 1 && r.last == 33333 + 33333 / 7); }
    { Run r(50000); r.go(2, 5, 50, 0); r.go(600, 0, 60, 0); CHECK("it comes all the way back", r.q.currentKbps() == 50000); }
    { Run r(50000); r.go(2, 5, 50, 0); r.go(15, 0, 60, 0); r.go(5, 5, 50, 0); const int n = r.changes; r.go(20, 0, 60, 0);
      CHECK("after a raise that was too much, it waits longer", r.changes == n); r.go(12, 0, 60, 0); CHECK("then tries again", r.changes == n + 1); }
    { Run r(50000); CHECK("chosen by hand", r.q.choose(80000, 5000) == 80000 && r.q.ceilingKbps() == 80000);
      r.now = 5000; r.go(600, 0, 60, 0); CHECK("a choice stays put while it's clean", r.q.currentKbps() == 80000); }
    { Run r(50000); r.q.choose(10000, 1000); r.now = 1000; r.go(600, 0, 60, 0); CHECK("never above the choice", r.q.currentKbps() == 10000);
      r.go(60, 10, 30, 0); CHECK("a low choice is its own floor", r.q.currentKbps() == 10000); }
    { Run r(50000, false); r.go(60, 10, 30, 90); CHECK("off means off", r.changes == 0); CHECK("but a choice still works", r.q.choose(30000, 1) == 30000); }
    { Run r(50000); r.q.disable(); r.go(60, 10, 30, 90); CHECK("a PC that can't change it isn't asked", r.changes == 0 && r.q.choose(30000, 1) == 0); }

    CHECK("a code for a short text", QrCode::make("hello").size() == 21);
    CHECK("the longest text that fits", QrCode::make(std::string(213, 'x')).size() == 57);
    CHECK("a text that's too long", QrCode::make(std::string(214, 'x')).empty());

    printf("%d failed\n", s_Failed);
    return s_Failed ? 1 : 0;
}
