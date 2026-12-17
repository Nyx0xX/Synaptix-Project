// AutoReconnectTests entry. Usage: AutoReconnectTests.exe [protocol|core|tls|bridge ...]  (default: all suites)
#include "TestSuites.h"

#include <cstdio>
#include <cstring>

namespace {
struct Suite { const char* name; int (*run)(); };
}

int main(int argc, char** argv) {
    const Suite suites[] = {
        {"protocol", &RunProtocolTests},
        {"core", &RunCoreTests},
        {"tls", &RunTlsTests},
        {"bridge", &RunBridgeTests},
    };
    int failures = 0, ran = 0;
    for (const Suite& s : suites) {
        bool selected = (argc <= 1);
        for (int i = 1; i < argc; ++i) if (std::strcmp(argv[i], s.name) == 0) selected = true;
        if (!selected) continue;
        std::printf("=== suite: %s ===\n", s.name);
        std::fflush(stdout);
        const int f = s.run();
        std::printf("=== suite %s: %s (%d failure%s) ===\n", s.name, f == 0 ? "OK" : "FAILED", f, f == 1 ? "" : "s");
        std::fflush(stdout);
        failures += f;
        ++ran;
    }
    if (ran == 0) { std::printf("no suite selected\n"); return 2; }
    std::printf("AutoReconnectTests: %d suite(s), %d failure(s)\n", ran, failures);
    return failures == 0 ? 0 : 1;
}
