#include "object_destroy_watch.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace {

using namespace fallout;

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            std::fprintf(stderr, "object_destroy_watch_test:%d: FAILED: %s\n", __LINE__, #expr);   \
            return EXIT_FAILURE;                                                                   \
        }                                                                                          \
    } while (0)

} // namespace

int main()
{
    int tokenA = 1;
    int tokenB = 2;
    const void* pA = &tokenA;
    const void* pB = &tokenB;

    // 1. Basic watch semantics and nullptr behavior.
    {
        ScopedObjectDestroyWatch nullWatch(nullptr);
        CHECK(!nullWatch.destroyed());
        notifyObjectWatchDestroyed(&tokenA); // nothing watching tokenA yet (nullWatch must stay false)
        CHECK(!nullWatch.destroyed());

        ScopedObjectDestroyWatch watchA(pA);
        CHECK(!watchA.destroyed());
        notifyObjectWatchDestroyed(pB);
        CHECK(!watchA.destroyed());
        notifyObjectWatchDestroyed(pA);
        CHECK(watchA.destroyed());
        notifyObjectWatchDestroyed(pA); // idempotent
        CHECK(watchA.destroyed());
    }

    // 2. Nested scope deeper than legacy 32 slots must still work at every level.
    {
        constexpr int kDepth = 128;
        std::vector<std::unique_ptr<ScopedObjectDestroyWatch>> watches;
        int tokens[kDepth] = {};
        for (int i = 0; i < kDepth; i++) {
            watches.emplace_back(new ScopedObjectDestroyWatch(&tokens[i]));
            CHECK(!watches.back()->destroyed());
        }
        // Notify destruction of last token and a middle token.
        notifyObjectWatchDestroyed(&tokens[kDepth - 1]);
        notifyObjectWatchDestroyed(&tokens[60]);
        for (int i = 0; i < kDepth; i++) {
            bool expected = (i == kDepth - 1 || i == 60);
            if (watches[i]->destroyed() != expected) {
                std::fprintf(stderr, "depth %d expected destroyed=%d\n", i, static_cast<int>(expected));
                return EXIT_FAILURE;
            }
        }
        // Non-LIFO destruction order: destroy outer watch first, then inner ones in shuffled order.
        std::vector<int> order;
        for (int i = 0; i < kDepth; i++) {
            order.push_back(i);
        }
        // Simple deterministic permutation (odd indices then even indices descending).
        for (int i = kDepth - 1; i >= 0; i -= 2) {
            watches[i].reset();
        }
        for (int i = kDepth - 2; i >= 0; i -= 2) {
            watches[i].reset();
        }
        for (const auto& w : watches) {
            CHECK(w == nullptr);
        }
        // All destroyed: a fresh watch on a new token must not inherit stale state.
        int freshToken = 42;
        ScopedObjectDestroyWatch fresh(&freshToken);
        CHECK(!fresh.destroyed());
    }

    // 3. Multiple watches for the same object all report destroyed; scope cleanup
    //    leaves later unrelated watches unaffected (non-LIFO lifetime).
    {
        int t1 = 7;
        int t2 = 8;
        auto* outer = new ScopedObjectDestroyWatch(&t1);
        ScopedObjectDestroyWatch inner1(&t2);
        ScopedObjectDestroyWatch inner2(&t1);
        delete outer; // non-LIFO: outer destroyed before inner watches
        notifyObjectWatchDestroyed(&t1);
        CHECK(!inner1.destroyed());
        CHECK(inner2.destroyed());
    }

    std::printf("object_destroy_watch_test: ok\n");
    return EXIT_SUCCESS;
}
