#include "quest_tracker.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

using namespace fallout;

#define CHECK(expr)                                                                         \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            std::fprintf(stderr, "quest_tracker_test:%d: FAILED: %s\n", __LINE__, #expr);   \
            return EXIT_FAILURE;                                                            \
        }                                                                                   \
    } while (0)

QuestDefInput makeDef(
    int index,
    int locationMsgId,
    int descMsgId,
    int gvar,
    int displayThreshold,
    int completedThreshold,
    int gvarValue,
    const std::string& locationName,
    const std::string& description,
    bool isCurrentCity = false)
{
    QuestDefInput def;
    def.questKey = -1;
    def.questIndex = index;
    def.locationMsgId = locationMsgId;
    def.descriptionMsgId = descMsgId;
    def.gvar = gvar;
    def.displayThreshold = displayThreshold;
    def.completedThreshold = completedThreshold;
    def.gvarValue = gvarValue;
    def.locationName = locationName;
    def.description = description;
    def.isCurrentCity = isCurrentCity;
    return def;
}

} // namespace

int main()
{
    // 1. syncBaseline: snapshots active/completed silently with 0 toasts.
    {
        QuestTrackerState state;
        std::vector<QuestDefInput> defs = {
            makeDef(0, 1500, 100, 10, 1, 2, 1, "Arroyo", "Pass the Temple of Trials", true),
            makeDef(1, 1501, 200, 11, 1, 3, 3, "Den", "Rescue Vic", false),
            makeDef(2, 1502, 300, 12, 1, 2, 0, "Klamath", "Help Torr", false),
        };
        state.syncBaseline(defs);
        CHECK(state.isBaselineSynced());

        int active = -1, completed = -1, total = -1;
        state.getCounts(&active, &completed, &total);
        CHECK(active == 1);
        CHECK(completed == 1);
        CHECK(total == 2);

        QuestTransitionToast toast;
        CHECK(!state.popToast(&toast));

        // Stable poll emits 0 toasts.
        state.pollTransitions(defs);
        CHECK(!state.popToast(&toast));
    }

    // 2. pollTransitions: active transition, completion transition, and direct jump.
    {
        QuestTrackerState state;
        std::vector<QuestDefInput> defs = {
            makeDef(0, 1500, 100, 10, 1, 2, 0, "Arroyo", "Kill plants", true),
            makeDef(1, 1501, 200, 11, 1, 3, 0, "Den", "Pay Rebecca", false),
            makeDef(2, 1502, 300, 12, 1, 2, 0, "Klamath", "Skin geckos", false),
        };
        state.syncBaseline(defs);

        // Quest 0 becomes active (0 -> 1); Quest 2 jumps directly from hidden to completed (0 -> 2).
        defs[0].gvarValue = 1;
        defs[2].gvarValue = 2;
        state.pollTransitions(defs);

        QuestTransitionToast t1;
        CHECK(state.popToast(&t1));
        CHECK(!t1.isCompleted);
        CHECK(t1.locationName == "Arroyo");
        CHECK(t1.description == "Kill plants");

        QuestTransitionToast t2;
        CHECK(state.popToast(&t2));
        CHECK(t2.isCompleted);
        CHECK(t2.locationName == "Klamath");
        CHECK(t2.description == "Skin geckos");

        QuestTransitionToast tEmpty;
        CHECK(!state.popToast(&tEmpty));

        // Quest 1 becomes active (0 -> 1), then Quest 0 completes (1 -> 2).
        defs[1].gvarValue = 1;
        defs[0].gvarValue = 2;
        state.pollTransitions(defs);

        CHECK(state.popToast(&t1));
        CHECK(t1.isCompleted);
        CHECK(t1.locationName == "Arroyo");

        CHECK(state.popToast(&t2));
        CHECK(!t2.isCompleted);
        CHECK(t2.locationName == "Den");
        CHECK(!state.popToast(&tEmpty));

        auto completedItems = state.getItems(QuestFilterTab::Completed);
        CHECK(completedItems.size() == 2);
        // Most recently completed (Arroyo) comes first.
        CHECK(completedItems[0].locationName == "Arroyo");
        CHECK(completedItems[1].locationName == "Klamath");
        CHECK(completedItems[0].completedSeq > completedItems[1].completedSeq);
    }

    // 3. Pinning limit (max 3), auto-unpin on completion, and sorting rules.
    {
        QuestTrackerState state;
        std::vector<QuestDefInput> defs = {
            makeDef(0, 1500, 100, 10, 1, 2, 1, "Arroyo", "Quest A", false),
            makeDef(1, 1501, 200, 11, 1, 2, 1, "Den", "Quest B", true),
            makeDef(2, 1502, 300, 12, 1, 2, 1, "Klamath", "Quest C", false),
            makeDef(3, 1503, 400, 13, 1, 2, 1, "Modoc", "Quest D", false),
            makeDef(4, 1504, 500, 14, 1, 2, 2, "Vault City", "Quest E (Done)", false),
        };
        state.syncBaseline(defs);

        // Increase acceptedSeq on Quest C by transitioning a 6th quest after baseline.
        defs.push_back(makeDef(5, 1505, 600, 15, 1, 2, 1, "Gecko", "Quest F (Newest)", false));
        state.pollTransitions(defs);
        QuestTransitionToast ignore;
        CHECK(state.popToast(&ignore));

        auto active = state.getItems(QuestFilterTab::Active);
        CHECK(active.size() == 5);
        // Sorting without pins: isCurrentCity (Den, idx 1) -> acceptedSeq desc (Gecko, idx 5) -> questIndex asc (0, 2, 3).
        CHECK(active[0].locationName == "Den");
        CHECK(active[1].locationName == "Gecko");
        CHECK(active[2].locationName == "Arroyo");
        CHECK(active[3].locationName == "Klamath");
        CHECK(active[4].locationName == "Modoc");

        int keyA = active[2].questKey;
        int keyC = active[3].questKey;
        int keyD = active[4].questKey;
        int keyF = active[1].questKey;

        // Completed or unknown quest cannot be pinned.
        auto done = state.getItems(QuestFilterTab::Completed);
        CHECK(done.size() == 1);
        CHECK(state.togglePin(done[0].questKey) == QuestPinToggleResult::InvalidOrCompleted);
        CHECK(state.togglePin(99999999) == QuestPinToggleResult::InvalidOrCompleted);

        // Pin 3 quests -> OK; 4th -> LimitReached.
        CHECK(state.togglePin(keyA) == QuestPinToggleResult::Pinned);
        CHECK(state.togglePin(keyC) == QuestPinToggleResult::Pinned);
        CHECK(state.togglePin(keyD) == QuestPinToggleResult::Pinned);
        CHECK(state.togglePin(keyF) == QuestPinToggleResult::LimitReached);
        CHECK(state.pinnedQuestKeys().size() == 3);

        // City pin queries (by WorldAreaId, locationMsgId, and city name).
        CHECK(state.cityHasPinnedQuest(0));      // Arroyo area id -> 1500
        CHECK(state.cityHasPinnedQuest(1502));   // Klamath locationMsgId
        CHECK(state.cityNameHasPinnedQuest("modoc"));
        CHECK(!state.cityHasPinnedQuest(5));     // Gecko not pinned

        // Pinned quests sort first; among pinned, currentCity desc -> acceptedSeq desc -> questIndex asc.
        active = state.getItems(QuestFilterTab::Active);
        CHECK(active[0].pinned && active[1].pinned && active[2].pinned);
        CHECK(!active[3].pinned && !active[4].pinned);

        // Completing Quest A auto-unpins it, freeing a slot for Quest F.
        defs[0].gvarValue = 2;
        state.pollTransitions(defs);
        CHECK(!state.isPinned(keyA));
        CHECK(!state.cityHasPinnedQuest(0));
        CHECK(state.pinnedQuestKeys().size() == 2);
        CHECK(state.togglePin(keyF) == QuestPinToggleResult::Pinned);
        CHECK(state.cityNameHasPinnedQuest("GECKO"));

        // Unpinning returns Unpinned.
        CHECK(state.togglePin(keyC) == QuestPinToggleResult::Unpinned);
        CHECK(!state.isPinned(keyC));
    }

    // 4. Sidecar INI serialization / deserialization roundtrip.
    {
        QuestTrackerState src;
        std::vector<QuestDefInput> defs = {
            makeDef(0, 1500, 100, 10, 1, 2, 1, "Arroyo", "Quest A", true),
            makeDef(1, 1501, 200, 11, 1, 2, 0, "Den", "Quest B", false),
        };
        src.syncBaseline(defs);
        defs[1].gvarValue = 1;
        src.pollTransitions(defs);
        auto active = src.getItems(QuestFilterTab::Active);
        int denKey = -1;
        for (const auto& item : active) {
            if (item.locationName == "Den") {
                denKey = item.questKey;
            }
        }
        CHECK(denKey >= 0);
        CHECK(src.togglePin(denKey) == QuestPinToggleResult::Pinned);
        auto srcActive = src.getItems(QuestFilterTab::Active);
        CHECK(srcActive.size() == 2);
        CHECK(srcActive[0].locationName == "Den");
        std::string ini = src.serializeMetaIni();

        // Load order A: deserializeMetaIni before syncBaseline (load-game flow).
        QuestTrackerState dst;
        CHECK(dst.deserializeMetaIni(ini));
        dst.syncBaseline(defs);
        CHECK(dst.isPinned(denKey));
        CHECK(dst.nextSeq() == src.nextSeq());
        QuestTransitionToast toast;
        CHECK(!dst.popToast(&toast));

        auto dstActive = dst.getItems(QuestFilterTab::Active);
        CHECK(dstActive.size() == 2);
        CHECK(dstActive[0].locationName == "Den"); // pinned beats currentCity
        CHECK(dstActive[0].acceptedSeq == srcActive[0].acceptedSeq);

        // Load order B: syncBaseline before deserializeMetaIni.
        QuestTrackerState dst2;
        dst2.syncBaseline(defs);
        CHECK(dst2.deserializeMetaIni(ini));
        CHECK(dst2.isPinned(denKey));

        // Invalid/empty INI fails cleanly.
        QuestTrackerState bad;
        CHECK(!bad.deserializeMetaIni(""));
        CHECK(!bad.deserializeMetaIni("[other]\nfoo=bar\n"));

        // Optional [handheld_save] player_level sidecar roundtrip (backwards-compatible with QuestTrackerState).
        std::string iniWithLevel = src.serializeMetaIni(12);
        CHECK(QuestTrackerState::parsePlayerLevelFromMetaIni(ini) == -1);
        CHECK(QuestTrackerState::parsePlayerLevelFromMetaIni(iniWithLevel) == 12);
        CHECK(QuestTrackerState::parsePlayerLevelFromMetaIni("") == -1);
        CHECK(QuestTrackerState::parsePlayerLevelFromMetaIni("[handheld_save]\nplayer_level=0\n") == -1);
        CHECK(QuestTrackerState::parsePlayerLevelFromMetaIni("[handheld_save]\nplayer_level=abc\n") == -1);
        QuestTrackerState dstWithLevel;
        CHECK(dstWithLevel.deserializeMetaIni(iniWithLevel));
        dstWithLevel.syncBaseline(defs);
        CHECK(dstWithLevel.isPinned(denKey));
        CHECK(dstWithLevel.nextSeq() == src.nextSeq());
    }

    // 5. UTF-8 and raw DBCS (GB18030 / Big5) city name safety (no trail-byte ASCII folding collision).
    {
        QuestTrackerState state;
        // Big5 "十" = 0xA4 0x5A ('Z') vs Big5 "么" = 0xA4 0x7A ('z'): naive ASCII tolower collides!
        const std::string big5Ten("\xA4\x5A", 2);
        const std::string big5Me("\xA4\x7A", 2);
        const std::string mixedUpper = std::string("Vault ") + big5Ten;
        const std::string mixedLower = std::string("vault ") + big5Ten;
        const std::string mixedWrong = std::string("vault ") + big5Me;

        std::vector<QuestDefInput> defs = {
            makeDef(0, 1500, 100, 10, 1, 2, 1, big5Ten, "DBCS Quest", false),
            makeDef(1, 1501, 200, 11, 1, 2, 1, mixedUpper, "Mixed DBCS Quest", false),
            makeDef(2, 1502, 300, 12, 1, 2, 1, "阿罗由 Sector-A", "UTF-8 Quest", false),
        };
        state.syncBaseline(defs);
        auto active = state.getItems(QuestFilterTab::Active);
        CHECK(active.size() == 3);
        for (const auto& item : active) {
            CHECK(state.togglePin(item.questKey) == QuestPinToggleResult::Pinned);
        }

        CHECK(state.cityNameHasPinnedQuest(big5Ten.c_str()));
        CHECK(!state.cityNameHasPinnedQuest(big5Me.c_str()));
        CHECK(state.cityNameHasPinnedQuest(mixedLower.c_str()));
        CHECK(!state.cityNameHasPinnedQuest(mixedWrong.c_str()));
        CHECK(state.cityNameHasPinnedQuest("阿罗由 sector-a"));
        CHECK(!state.cityNameHasPinnedQuest("克拉马斯 sector-a"));
    }

    // 6. Premature completion guard via completionOverride (e.g. Hakunin's Evil Plants:
    //    killing spore plants sets gvar(9)=7 >= vanilla comp(6), while reward turn-in sets gvar(8)=2).
    {
        QuestTrackerState state;
        std::vector<QuestDefInput> defs = {
            makeDef(0, 1500, 100, 9, 2, 6, 4, "Arroyo", "Kill the evil plants", true),
        };
        defs[0].completionOverride = -1; // gvar(9)>=7 & gvar(8)>=2 is false
        state.syncBaseline(defs);

        auto active = state.getItems(QuestFilterTab::Active);
        CHECK(active.size() == 1);
        const int key = active[0].questKey;
        CHECK(state.togglePin(key) == QuestPinToggleResult::Pinned);

        // Killing the plants pushes gvar(9) to 7 (>= vanilla threshold 6), but reward is uncollected!
        defs[0].gvarValue = 7;
        defs[0].completionOverride = -1;
        QuestPollResult midRes = state.pollTransitions(defs);
        CHECK(!midRes.anyCompleted);
        CHECK(state.isPinned(key));
        CHECK(state.getItems(QuestFilterTab::Active).size() == 1);
        CHECK(state.getItems(QuestFilterTab::Completed).empty());
        QuestTransitionToast t;
        CHECK(!state.popToast(&t));

        // Returning to Hakunin collects Healing Powder -> gvar(8)=2 -> completionOverride becomes +1 while gvar(9) stays 7.
        defs[0].completionOverride = 1;
        QuestPollResult doneRes = state.pollTransitions(defs);
        CHECK(doneRes.anyCompleted);
        CHECK(!state.isPinned(key));
        CHECK(state.getItems(QuestFilterTab::Active).empty());
        CHECK(state.getItems(QuestFilterTab::Completed).size() == 1);
        CHECK(state.popToast(&t));
        CHECK(t.isCompleted);
        CHECK(t.locationName == "Arroyo");
    }

    std::printf("quest_tracker_test: ok\n");
    return EXIT_SUCCESS;
}
