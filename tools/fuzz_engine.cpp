// Differential fuzz driver: runs every fast engine against the reference engine over many
// (profile, seed) streams in parallel and prints a summary. Exit status is non-zero on the first
// mismatch, after printing the replayable failure report.
//
//   fuzz_engine [--seeds N] [--commands M] [--first-seed S] [--profile NAME] [--threads T]

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "bistlab/matching/fast_engine.hpp"
#include "bistlab/testing/fuzz_harness.hpp"

namespace {

using bistlab::testing::FuzzResult;
using bistlab::testing::GeneratorProfile;

struct Task {
    const GeneratorProfile* profile;
    std::uint64_t seed;
    std::size_t engine;  // 0 = sorted_vector, 1 = ladder
};

constexpr std::size_t kEngines = 2;

const char* engine_name(std::size_t e) {
    return e == 0 ? bistlab::matching::SortedVectorEngine::kName
                  : bistlab::matching::LadderEngine::kName;
}

FuzzResult run_task(const Task& t, std::uint64_t commands) {
    return t.engine == 0 ? bistlab::testing::fuzz_compare<bistlab::matching::SortedVectorEngine>(
                               *t.profile, t.seed, commands)
                         : bistlab::testing::fuzz_compare<bistlab::matching::LadderEngine>(
                               *t.profile, t.seed, commands);
}

int run(int argc, char** argv) {
    std::uint64_t seeds = 8;
    std::uint64_t commands = 100'000;
    std::uint64_t first_seed = 1;
    unsigned threads = std::max(1U, std::thread::hardware_concurrency());
    const char* only_profile = nullptr;

    for (int i = 1; i < argc; ++i) {
        const auto is = [&](const char* name) {
            return std::strcmp(argv[i], name) == 0 && i + 1 < argc;
        };
        if (is("--seeds")) {
            seeds = std::strtoull(argv[++i], nullptr, 10);
        } else if (is("--commands")) {
            commands = std::strtoull(argv[++i], nullptr, 10);
        } else if (is("--first-seed")) {
            first_seed = std::strtoull(argv[++i], nullptr, 10);
        } else if (is("--threads")) {
            threads = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (is("--profile")) {
            only_profile = argv[++i];
        } else {
            std::cerr
                << "usage: " << argv[0]
                << " [--seeds N] [--commands M] [--first-seed S] [--profile NAME] [--threads T]\n";
            return 2;
        }
    }

    std::vector<Task> tasks;
    for (const GeneratorProfile& p : bistlab::testing::fuzz_profiles()) {
        if (only_profile != nullptr && std::strcmp(only_profile, p.name) != 0)
            continue;
        for (std::uint64_t s = first_seed; s < first_seed + seeds; ++s) {
            for (std::size_t e = 0; e < kEngines; ++e)
                tasks.push_back(Task{&p, s, e});
        }
    }
    if (tasks.empty()) {
        std::cerr << "no matching profile\n";
        return 2;
    }

    std::cout << "fuzz_engine: " << tasks.size() << " tasks (profiles x seeds x engines), "
              << commands << " commands each, " << threads << " threads\n";

    std::atomic<std::size_t> next{0};
    std::atomic<bool> failed{false};
    std::mutex mu;
    std::array<std::uint64_t, kEngines> total_commands{};
    std::array<std::uint64_t, kEngines> total_events{};
    std::array<std::uint64_t, kEngines> total_trades{};

    const auto start = std::chrono::steady_clock::now();
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; ++t) {
        pool.emplace_back([&] {
            for (;;) {
                const std::size_t i = next.fetch_add(1);
                if (i >= tasks.size() || failed.load())
                    return;
                const FuzzResult r = run_task(tasks[i], commands);
                const std::lock_guard<std::mutex> lock(mu);
                if (!r.ok) {
                    if (!failed.exchange(true)) {
                        std::cerr << "engine=" << engine_name(tasks[i].engine) << '\n'
                                  << r.failure << '\n';
                    }
                    return;
                }
                total_commands[tasks[i].engine] += r.commands;
                total_events[tasks[i].engine] += r.events;
                total_trades[tasks[i].engine] +=
                    r.event_counts[static_cast<std::size_t>(bistlab::matching::EventType::Trade)];
            }
        });
    }
    for (auto& th : pool)
        th.join();
    const double secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    if (failed.load()) {
        std::cout << "RESULT: FAIL (see report on stderr)\n";
        return 1;
    }
    for (std::size_t e = 0; e < kEngines; ++e) {
        std::cout << "engine " << engine_name(e) << ": commands=" << total_commands[e]
                  << " events=" << total_events[e] << " trades=" << total_trades[e]
                  << " -- all identical to reference\n";
    }
    std::cout << "wall time: " << secs << " s\n";
    std::cout << "RESULT: PASS\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "fatal: " << e.what() << '\n';
        return 3;
    }
}
