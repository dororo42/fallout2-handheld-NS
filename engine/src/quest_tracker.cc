#include "quest_tracker.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <unordered_map>

#if !defined(QUEST_TRACKER_LOGIC_ONLY)
#include "exploration_ux.h"
#include "game.h"
#include "game_sound.h"
#include "input.h"
#include "loadsave.h"
#include "map.h"
#include "message.h"
#include "pipboy.h"
#include "platform_compat.h"
#include "quest_guidance.h"
#include "save_storage.h"
#include "settings.h"
#include "stat.h"
#include "svga.h"
#include "worldmap.h"
#endif

namespace fallout {

namespace {

    constexpr int kMapCityMessageOffset = 1500;
    constexpr const char* kQuestMetaFileName = "handheld_meta.ini";

    int resolveQuestKey(const QuestDefInput& def)
    {
        if (def.questKey >= 0) {
            return def.questKey;
        }
        if (def.locationMsgId != 0 || def.descriptionMsgId != 0 || def.gvar != 0) {
            uint32_t h = 2166136261u;
            auto mix = [&](uint32_t v) {
                for (int b = 0; b < 4; b++) {
                    h ^= (v >> (b * 8)) & 0xFFu;
                    h *= 16777619u;
                }
            };
            mix(static_cast<uint32_t>(def.locationMsgId));
            mix(static_cast<uint32_t>(def.descriptionMsgId));
            mix(static_cast<uint32_t>(def.gvar));
            int key = static_cast<int>(h & 0x7FFFFFFFu);
            return key == 0 ? 1 : key;
        }
        return def.questIndex >= 0 ? def.questIndex : 0;
    }

    bool isAsciiSpaceChar(char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    std::string trimCopy(const std::string& s)
    {
        size_t start = 0;
        while (start < s.size() && isAsciiSpaceChar(s[start])) {
            ++start;
        }
        if (s.size() - start >= 3
            && static_cast<unsigned char>(s[start]) == 0xEF
            && static_cast<unsigned char>(s[start + 1]) == 0xBB
            && static_cast<unsigned char>(s[start + 2]) == 0xBF) {
            start += 3;
            while (start < s.size() && isAsciiSpaceChar(s[start])) {
                ++start;
            }
        }
        size_t end = s.size();
        while (end > start && isAsciiSpaceChar(s[end - 1])) {
            --end;
        }
        return s.substr(start, end - start);
    }

    bool isValidUtf8Bytes(const char* s, size_t len)
    {
        size_t i = 0;
        while (i < len) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) {
                ++i;
            } else if (c >= 0xC2 && c <= 0xDF) {
                if (i + 1 >= len || (static_cast<unsigned char>(s[i + 1]) & 0xC0) != 0x80) {
                    return false;
                }
                i += 2;
            } else if (c >= 0xE0 && c <= 0xEF) {
                if (i + 2 >= len) {
                    return false;
                }
                unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
                unsigned char c2 = static_cast<unsigned char>(s[i + 2]);
                if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80) {
                    return false;
                }
                if ((c == 0xE0 && c1 < 0xA0) || (c == 0xED && c1 >= 0xA0)) {
                    return false;
                }
                i += 3;
            } else if (c >= 0xF0 && c <= 0xF4) {
                if (i + 3 >= len) {
                    return false;
                }
                unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
                unsigned char c2 = static_cast<unsigned char>(s[i + 2]);
                unsigned char c3 = static_cast<unsigned char>(s[i + 3]);
                if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 || (c3 & 0xC0) != 0x80) {
                    return false;
                }
                if ((c == 0xF0 && c1 < 0x90) || (c == 0xF4 && c1 >= 0x90)) {
                    return false;
                }
                i += 4;
            } else {
                return false;
            }
        }
        return true;
    }

    bool equalsCityNameSafe(const std::string& a, const char* b)
    {
        if (b == nullptr) {
            return false;
        }
        size_t bLen = std::strlen(b);
        if (a.size() != bLen) {
            return false;
        }
        auto foldAscii = [](unsigned char ch) -> unsigned char {
            return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch + ('a' - 'A')) : ch;
        };
        if (isValidUtf8Bytes(a.data(), a.size()) && isValidUtf8Bytes(b, bLen)) {
            for (size_t i = 0; i < bLen; i++) {
                unsigned char ca = static_cast<unsigned char>(a[i]);
                unsigned char cb = static_cast<unsigned char>(b[i]);
                if (ca < 0x80 && cb < 0x80) {
                    if (foldAscii(ca) != foldAscii(cb)) {
                        return false;
                    }
                } else if (ca != cb) {
                    return false;
                }
            }
            return true;
        }
        // Raw DBCS (GB18030 / GBK / Big5): keep lead+trail byte pairs intact so
        // trail bytes in 0x41..0x5A / 0x61..0x7A are never case-folded.
        size_t i = 0;
        while (i < bLen) {
            unsigned char ca = static_cast<unsigned char>(a[i]);
            unsigned char cb = static_cast<unsigned char>(b[i]);
            bool aLead = (ca >= 0x81 && ca <= 0xFE && i + 1 < bLen);
            bool bLead = (cb >= 0x81 && cb <= 0xFE && i + 1 < bLen);
            if (aLead != bLead) {
                return false;
            }
            if (aLead) {
                if (ca != cb || static_cast<unsigned char>(a[i + 1]) != static_cast<unsigned char>(b[i + 1])) {
                    return false;
                }
                i += 2;
            } else {
                if (foldAscii(ca) != foldAscii(cb)) {
                    return false;
                }
                ++i;
            }
        }
        return true;
    }

    bool parseIntStrict(const std::string& s, int* out)
    {
        std::string t = trimCopy(s);
        if (t.empty() || out == nullptr) {
            return false;
        }
        char* endPtr = nullptr;
        errno = 0;
        long v = std::strtol(t.c_str(), &endPtr, 10);
        if (endPtr == t.c_str() || *endPtr != '\0' || errno == ERANGE || v < INT_MIN || v > INT_MAX) {
            return false;
        }
        *out = static_cast<int>(v);
        return true;
    }

    bool parseUint32Strict(const std::string& s, uint32_t* out)
    {
        std::string t = trimCopy(s);
        if (t.empty() || t[0] == '-' || out == nullptr) {
            return false;
        }
        char* endPtr = nullptr;
        errno = 0;
        unsigned long v = std::strtoul(t.c_str(), &endPtr, 10);
        if (endPtr == t.c_str() || *endPtr != '\0' || errno == ERANGE || v > static_cast<unsigned long>(UINT32_MAX)) {
            return false;
        }
        *out = static_cast<uint32_t>(v);
        return true;
    }

    void sortActiveItems(std::vector<QuestItemView>& items)
    {
        std::sort(items.begin(), items.end(), [](const QuestItemView& a, const QuestItemView& b) {
            if (a.pinned != b.pinned) {
                return a.pinned > b.pinned;
            }
            if (a.isCurrentCity != b.isCurrentCity) {
                return a.isCurrentCity > b.isCurrentCity;
            }
            if (a.acceptedSeq != b.acceptedSeq) {
                return a.acceptedSeq > b.acceptedSeq;
            }
            return a.questIndex < b.questIndex;
        });
    }

    void sortCompletedItems(std::vector<QuestItemView>& items)
    {
        std::sort(items.begin(), items.end(), [](const QuestItemView& a, const QuestItemView& b) {
            if (a.completedSeq != b.completedSeq) {
                return a.completedSeq > b.completedSeq;
            }
            return a.questIndex < b.questIndex;
        });
    }

    bool evaluateDefCompleted(const QuestDefInput& def)
    {
        if (def.completionOverride == 2) {
            return false;
        }
        if (def.completionOverride > 0) {
            return true;
        }
        if (def.completionOverride < 0) {
            return false;
        }
        return def.gvarValue >= def.completedThreshold;
    }

    QuestItemView makeItemView(const QuestDefInput& def, int key, bool completed, uint32_t acceptedSeq, uint32_t completedSeq, bool pinned)
    {
        QuestItemView view;
        view.questKey = key;
        view.questIndex = def.questIndex;
        view.locationMsgId = def.locationMsgId;
        view.locationName = def.locationName;
        view.description = def.description;
        view.gvar = def.gvar;
        view.displayThreshold = def.displayThreshold;
        view.completedThreshold = def.completedThreshold;
        view.completed = completed;
        view.pinned = pinned;
        view.isCurrentCity = def.isCurrentCity;
        view.acceptedSeq = acceptedSeq;
        view.completedSeq = completedSeq;
        return view;
    }

} // namespace

bool questTrackerRepairVanillaShiftIfRpuMsg(std::vector<QuestShiftEntry>* entries, const QuestRpuMsgProbes& probes)
{
    if (entries == nullptr) {
        return false;
    }

    bool modified = false;

    // 1. Den (1501): RPU inserted {201} (Lara's church guard) and {212} (Orphanage),
    // shifting 10 vanilla Den entries by +1 (201..210 -> 202..211).
    if (probes.hasDen212) {
        bool hasVanillaCarPart = false;
        bool hasVanillaLocket = false;
        bool hasRpuOrphan = false;
        for (const QuestShiftEntry& e : *entries) {
            if (e.location != 1501) {
                continue;
            }
            if (e.gvar == 550 && e.description == 202) {
                hasVanillaCarPart = true;
            } else if (e.gvar == 551 && e.description == 203) {
                hasVanillaLocket = true;
            } else if (e.gvar == 728 && e.description == 212) {
                hasRpuOrphan = true;
            }
        }
        if (!hasRpuOrphan && hasVanillaCarPart && hasVanillaLocket) {
            for (QuestShiftEntry& e : *entries) {
                if (e.location != 1501) {
                    continue;
                }
                int newDesc = e.description;
                if (e.gvar == 101 && e.description == 201) newDesc = 202;
                else if (e.gvar == 550 && e.description == 202) newDesc = 203;
                else if (e.gvar == 551 && e.description == 203) newDesc = 204;
                else if (e.gvar == 371 && e.description == 204) newDesc = 205;
                else if (e.gvar == 371 && e.description == 205) newDesc = 206;
                else if (e.gvar == 450 && e.description == 206) newDesc = 207;
                else if (e.gvar == 454 && e.description == 207) newDesc = 208;
                else if (e.gvar == 454 && e.description == 208) newDesc = 209;
                else if (e.gvar == 454 && e.description == 209) newDesc = 210;
                else if (e.gvar == 454 && e.description == 210) newDesc = 211;
                if (newDesc != e.description) {
                    e.description = newDesc;
                    modified = true;
                }
            }
        }
    }

    // 2. Gecko (1505): RPU inserted {603} (Economy Disk, GVAR 158),
    // shifting 3 vanilla Gecko entries by +1 (603..605 -> 604..606).
    if (probes.hasGecko606) {
        bool hasVanillaSuperRepairKit = false;
        bool hasVanillaPlasmaTransformer = false;
        bool hasVanillaWoody = false;
        bool hasRpuGeckoEntry = false;
        for (const QuestShiftEntry& e : *entries) {
            if (e.location != 1505) {
                continue;
            }
            if (e.gvar == 393 && e.description == 603) {
                hasVanillaSuperRepairKit = true;
            } else if (e.gvar == 160 && e.description == 604) {
                hasVanillaPlasmaTransformer = true;
            } else if (e.gvar == 616 && e.description == 605) {
                hasVanillaWoody = true;
            } else if ((e.gvar == 158 && e.description == 603) || (e.gvar == 616 && e.description == 606)) {
                hasRpuGeckoEntry = true;
            }
        }
        if (!hasRpuGeckoEntry && hasVanillaSuperRepairKit && hasVanillaPlasmaTransformer && hasVanillaWoody) {
            for (QuestShiftEntry& e : *entries) {
                if (e.location != 1505) {
                    continue;
                }
                int newDesc = e.description;
                if (e.gvar == 393 && e.description == 603) newDesc = 604;
                else if (e.gvar == 160 && e.description == 604) newDesc = 605;
                else if (e.gvar == 616 && e.description == 605) newDesc = 606;
                if (newDesc != e.description) {
                    e.description = newDesc;
                    modified = true;
                }
            }
        }
    }

    // 3. Redding (1513): RPU added {1399} (Excavator chip, GVAR 332) and reassigned
    // {1400} to Widow Rooney (GVAR 750), permuting 3 vanilla Redding entries.
    if (probes.hasRedding1399) {
        bool hasVanillaWhore = false;
        bool hasVanillaExcavator = false;
        bool hasVanillaBarBrawl = false;
        bool hasRpuReddingEntry = false;
        for (const QuestShiftEntry& e : *entries) {
            if (e.location != 1513) {
                continue;
            }
            if (e.gvar == 292 && e.description == 1400) {
                hasVanillaWhore = true;
            } else if (e.gvar == 332 && e.description == 1401) {
                hasVanillaExcavator = true;
            } else if (e.gvar == 380 && e.description == 1402) {
                hasVanillaBarBrawl = true;
            } else if ((e.gvar == 332 && e.description == 1399) || (e.gvar == 750 && e.description == 1400)) {
                hasRpuReddingEntry = true;
            }
        }
        if (!hasRpuReddingEntry && hasVanillaWhore && hasVanillaExcavator && hasVanillaBarBrawl) {
            for (QuestShiftEntry& e : *entries) {
                if (e.location != 1513) {
                    continue;
                }
                int newDesc = e.description;
                if (e.gvar == 292 && e.description == 1400) newDesc = 1402;
                else if (e.gvar == 332 && e.description == 1401) newDesc = 1399;
                else if (e.gvar == 380 && e.description == 1402) newDesc = 1401;
                if (newDesc != e.description) {
                    e.description = newDesc;
                    modified = true;
                }
            }
        }
    }

    return modified;
}

bool questTrackerRepairVanillaDenShiftIfRpuMsg(std::vector<QuestShiftEntry>* entries, bool hasRpuDenQuest212)
{
    QuestRpuMsgProbes probes;
    probes.hasDen212 = hasRpuDenQuest212;
    return questTrackerRepairVanillaShiftIfRpuMsg(entries, probes);
}

void QuestTrackerState::reset()
{
    items_.clear();
    knownRecords_.clear();
    pinnedKeys_.clear();
    toastQueue_.clear();
    preservedQuestGuidanceSection_.clear();
    nextSeq_ = 1;
    baselineSynced_ = false;
}

void QuestTrackerState::pushCustomToast(const std::string& text)
{
    if (text.empty()) {
        return;
    }
    QuestTransitionToast toast;
    toast.isCompleted = false;
    toast.description = text;
    toast.isCustom = true;
    toastQueue_.push_back(std::move(toast));
}

void QuestTrackerState::syncBaseline(const std::vector<QuestDefInput>& defs)
{
    for (const QuestItemView& item : items_) {
        KnownQuestRecord& rec = knownRecords_[item.questKey];
        if (item.acceptedSeq > 0) {
            rec.acceptedSeq = item.acceptedSeq;
        }
        if (item.completedSeq > 0) {
            rec.completedSeq = item.completedSeq;
        }
        rec.everAccepted = rec.everAccepted || (item.acceptedSeq > 0) || item.completed;
        rec.everCompleted = rec.everCompleted || item.completed || (item.completedSeq > 0);
    }

    items_.clear();
    toastQueue_.clear();

    uint32_t maxSeenSeq = nextSeq_ > 0 ? (nextSeq_ - 1) : 0;
    std::vector<int> validActiveKeys;

    for (const QuestDefInput& def : defs) {
        if (def.gvarValue < def.displayThreshold || def.completionOverride == 2) {
            continue;
        }
        int key = resolveQuestKey(def);
        bool completed = evaluateDefCompleted(def);

        uint32_t accSeq = 0;
        uint32_t compSeq = 0;
        KnownQuestRecord& rec = knownRecords_[key];
        accSeq = rec.acceptedSeq;
        compSeq = completed ? rec.completedSeq : 0;
        rec.everAccepted = true;
        if (completed) {
            rec.everCompleted = true;
        }

        maxSeenSeq = std::max(maxSeenSeq, std::max(accSeq, compSeq));

        bool pinned = false;
        if (!completed) {
            validActiveKeys.push_back(key);
            pinned = std::find(pinnedKeys_.begin(), pinnedKeys_.end(), key) != pinnedKeys_.end();
        }

        items_.push_back(makeItemView(def, key, completed, accSeq, compSeq, pinned));
    }

    // Prune any pinned keys that are completed or no longer active.
    std::vector<int> prunedPins;
    for (int pinKey : pinnedKeys_) {
        if (std::find(validActiveKeys.begin(), validActiveKeys.end(), pinKey) != validActiveKeys.end()
            && std::find(prunedPins.begin(), prunedPins.end(), pinKey) == prunedPins.end()) {
            prunedPins.push_back(pinKey);
            if (static_cast<int>(prunedPins.size()) >= kMaxPinnedQuests) {
                break;
            }
        }
    }
    pinnedKeys_ = std::move(prunedPins);

    for (QuestItemView& item : items_) {
        item.pinned = !item.completed && (std::find(pinnedKeys_.begin(), pinnedKeys_.end(), item.questKey) != pinnedKeys_.end());
    }

    if (nextSeq_ <= maxSeenSeq) {
        nextSeq_ = maxSeenSeq == UINT32_MAX ? UINT32_MAX : (maxSeenSeq + 1u);
    }
    if (nextSeq_ == 0) {
        nextSeq_ = 1;
    }
    baselineSynced_ = true;
}

QuestPollResult QuestTrackerState::pollTransitions(const std::vector<QuestDefInput>& defs)
{
    QuestPollResult result;
    if (defs.empty()) {
        return result;
    }
    if (!baselineSynced_) {
        syncBaseline(defs);
        return result;
    }

    struct PendingGvarToast {
        bool hasActive = false;
        int bestActiveThreshold = -2147483647 - 1;
        QuestTransitionToast activeToast;
        bool hasCompleted = false;
        int bestCompletedThreshold = -2147483647 - 1;
        QuestTransitionToast completedToast;
    };

    std::unordered_map<int, PendingGvarToast> toastByGvar;
    std::vector<int> gvarOrder;

    items_.clear();
    items_.reserve(defs.size());
    std::vector<int> validActiveKeys;
    validActiveKeys.reserve(defs.size());

    auto noteToastCandidate = [&](int gvar, bool isCompleted, int threshold, const QuestDefInput& def) {
        auto it = toastByGvar.find(gvar);
        if (it == toastByGvar.end()) {
            it = toastByGvar.emplace(gvar, PendingGvarToast {}).first;
            gvarOrder.push_back(gvar);
        }
        PendingGvarToast& pending = it->second;
        if (!isCompleted) {
            if (!pending.hasActive || threshold >= pending.bestActiveThreshold) {
                pending.hasActive = true;
                pending.bestActiveThreshold = threshold;
                pending.activeToast = { false, def.locationName, def.description };
            }
        } else {
            if (!pending.hasCompleted || threshold >= pending.bestCompletedThreshold) {
                pending.hasCompleted = true;
                pending.bestCompletedThreshold = threshold;
                pending.completedToast = { true, def.locationName, def.description };
            }
        }
    };

    for (const QuestDefInput& def : defs) {
        if (def.gvarValue < def.displayThreshold || def.completionOverride == 2) {
            continue;
        }
        int key = resolveQuestKey(def);
        bool currCompleted = evaluateDefCompleted(def);
        KnownQuestRecord& rec = knownRecords_[key];

        uint32_t accSeq = rec.acceptedSeq;
        uint32_t compSeq = rec.completedSeq;
        auto allocSeq = [&]() -> uint32_t {
            uint32_t seq = nextSeq_ == 0 ? 1u : nextSeq_;
            if (nextSeq_ != UINT32_MAX) {
                nextSeq_ = seq + 1u;
            }
            return seq;
        };

        if (!rec.everAccepted) {
            rec.everAccepted = true;
            accSeq = allocSeq();
            rec.acceptedSeq = accSeq;
            if (!currCompleted) {
                compSeq = 0;
                if (result.firstNewlyAcceptedKey < 0) {
                    result.firstNewlyAcceptedKey = key;
                }
                noteToastCandidate(def.gvar, false, def.displayThreshold, def);
            } else {
                // Direct jump from hidden to completed.
                rec.everCompleted = true;
                compSeq = allocSeq();
                rec.completedSeq = compSeq;
                pinnedKeys_.erase(std::remove(pinnedKeys_.begin(), pinnedKeys_.end(), key), pinnedKeys_.end());
                noteToastCandidate(def.gvar, true, def.completedThreshold, def);
            }
        } else if (currCompleted && !rec.everCompleted) {
            // Active -> Completed transition: auto-unpin and emit completion toast at most once.
            rec.everCompleted = true;
            compSeq = allocSeq();
            rec.completedSeq = compSeq;
            pinnedKeys_.erase(std::remove(pinnedKeys_.begin(), pinnedKeys_.end(), key), pinnedKeys_.end());
            noteToastCandidate(def.gvar, true, def.completedThreshold, def);
        } else if (!currCompleted) {
            compSeq = 0;
        }

        // Preserve monotonic completion flags in knownRecords_ regardless of transient GVAR dips.
        if (currCompleted) {
            rec.everCompleted = true;
        }

        bool pinned = false;
        if (!currCompleted) {
            validActiveKeys.push_back(key);
            pinned = std::find(pinnedKeys_.begin(), pinnedKeys_.end(), key) != pinnedKeys_.end();
        }

        items_.push_back(makeItemView(def, key, currCompleted, accSeq, compSeq, pinned));
    }

    // Emit at most one coalesced toast per GVAR, preferring completion over new
    // activation so simultaneous stage completion + next-stage activation never
    // swallows the completion banner and completion sound.
    for (int gvar : gvarOrder) {
        const PendingGvarToast& pending = toastByGvar[gvar];
        if (pending.hasCompleted) {
            toastQueue_.push_back(pending.completedToast);
            result.anyCompleted = true;
        } else if (pending.hasActive) {
            toastQueue_.push_back(pending.activeToast);
            result.anyAccepted = true;
        }
    }

    // Prune pinned keys if a quest disappeared below displayThreshold.
    pinnedKeys_.erase(
        std::remove_if(pinnedKeys_.begin(), pinnedKeys_.end(), [&](int k) {
            return std::find(validActiveKeys.begin(), validActiveKeys.end(), k) == validActiveKeys.end();
        }),
        pinnedKeys_.end());

    return result;
}

std::string QuestTrackerState::serializeMetaIni(int playerLevel, const std::string& extraSections) const
{
    std::ostringstream out;
    out << "[quest_tracker]\n";
    out << "next_seq=" << nextSeq_ << "\n";
    out << "pinned=";
    for (size_t i = 0; i < pinnedKeys_.size(); i++) {
        if (i > 0) {
            out << ",";
        }
        out << pinnedKeys_[i];
    }
    out << "\n\n[quest_states]\n";
    std::unordered_map<int, bool> written;
    written.reserve(items_.size() + knownRecords_.size());
    for (const QuestItemView& item : items_) {
        auto recIt = knownRecords_.find(item.questKey);
        uint32_t outAcc = item.acceptedSeq;
        uint32_t outComp = item.completedSeq;
        bool outDone = item.completed;
        if (recIt != knownRecords_.end()) {
            outAcc = std::max(outAcc, recIt->second.acceptedSeq);
            outComp = std::max(outComp, recIt->second.completedSeq);
            outDone = outDone || recIt->second.everCompleted;
        }
        out << item.questKey << "=" << outAcc << "," << outComp << "," << (outDone ? 1 : 0) << "\n";
        written[item.questKey] = true;
    }
    for (const auto& kv : knownRecords_) {
        if (written.find(kv.first) == written.end() && (kv.second.everAccepted || kv.second.everCompleted)) {
            out << kv.first << "=" << kv.second.acceptedSeq << "," << kv.second.completedSeq << "," << (kv.second.everCompleted ? 1 : 0) << "\n";
        }
    }
    if (playerLevel > 0) {
        out << "\n[handheld_save]\n";
        out << "player_level=" << playerLevel << "\n";
    }
    const std::string& guidanceBlock = !extraSections.empty() ? extraSections : preservedQuestGuidanceSection_;
    if (!guidanceBlock.empty()) {
        out << "\n" << guidanceBlock;
        if (guidanceBlock.back() != '\n') {
            out << "\n";
        }
    }
    return out.str();
}

int QuestTrackerState::parsePlayerLevelFromMetaIni(const std::string& iniText)
{
    if (iniText.empty()) {
        return -1;
    }

    std::string section;
    size_t pos = 0;
    while (pos < iniText.size()) {
        size_t nl = iniText.find('\n', pos);
        std::string line = nl == std::string::npos ? iniText.substr(pos) : iniText.substr(pos, nl - pos);
        pos = nl == std::string::npos ? iniText.size() : nl + 1;

        line = trimCopy(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = trimCopy(line.substr(1, line.size() - 2));
            continue;
        }

        if (section != "handheld_save") {
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = trimCopy(line.substr(0, eq));
        std::string val = trimCopy(line.substr(eq + 1));
        if (key == "player_level") {
            int level = -1;
            if (parseIntStrict(val, &level) && level > 0) {
                return level;
            }
            return -1;
        }
    }
    return -1;
}

bool QuestTrackerState::deserializeMetaIni(const std::string& iniText)
{
    if (iniText.empty()) {
        return false;
    }

    bool sawTrackerSection = false;
    uint32_t parsedNextSeq = 1;
    std::vector<int> parsedPins;
    std::string parsedGuidanceSection;

    struct SavedEntry {
        int questKey = 0;
        uint32_t acceptedSeq = 0;
        uint32_t completedSeq = 0;
        bool completed = false;
    };
    std::vector<SavedEntry> parsedEntries;

    std::string section;
    size_t pos = 0;
    while (pos < iniText.size()) {
        size_t nl = iniText.find('\n', pos);
        std::string line = nl == std::string::npos ? iniText.substr(pos) : iniText.substr(pos, nl - pos);
        pos = nl == std::string::npos ? iniText.size() : nl + 1;

        line = trimCopy(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = trimCopy(line.substr(1, line.size() - 2));
            if (section == "quest_tracker") {
                sawTrackerSection = true;
            } else if (section == "quest_guidance") {
                parsedGuidanceSection = "[quest_guidance]\n";
            }
            continue;
        }

        if (section == "quest_guidance") {
            parsedGuidanceSection += line;
            parsedGuidanceSection.push_back('\n');
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = trimCopy(line.substr(0, eq));
        std::string val = trimCopy(line.substr(eq + 1));

        if (section == "quest_tracker") {
            if (key == "next_seq") {
                uint32_t v = 1;
                if (parseUint32Strict(val, &v) && v > 0) {
                    parsedNextSeq = v;
                }
            } else if (key == "pinned") {
                size_t p = 0;
                while (p < val.size()) {
                    size_t comma = val.find(',', p);
                    std::string tok = comma == std::string::npos ? val.substr(p) : val.substr(p, comma - p);
                    int qk = 0;
                    if (parseIntStrict(tok, &qk) && std::find(parsedPins.begin(), parsedPins.end(), qk) == parsedPins.end()) {
                        if (static_cast<int>(parsedPins.size()) < kMaxPinnedQuests) {
                            parsedPins.push_back(qk);
                        }
                    }
                    if (comma == std::string::npos) {
                        break;
                    }
                    p = comma + 1;
                }
            }
        } else if (section == "quest_states") {
            int qk = 0;
            if (!parseIntStrict(key, &qk)) {
                continue;
            }
            size_t c1 = val.find(',');
            size_t c2 = c1 == std::string::npos ? std::string::npos : val.find(',', c1 + 1);
            if (c1 == std::string::npos || c2 == std::string::npos) {
                continue;
            }
            uint32_t accSeq = 0;
            uint32_t compSeq = 0;
            int doneFlag = 0;
            if (!parseUint32Strict(val.substr(0, c1), &accSeq)
                || !parseUint32Strict(val.substr(c1 + 1, c2 - c1 - 1), &compSeq)
                || !parseIntStrict(val.substr(c2 + 1), &doneFlag)) {
                continue;
            }
            parsedEntries.push_back({ qk, accSeq, compSeq, doneFlag != 0 });
        }
    }

    if (!sawTrackerSection) {
        return false;
    }

    nextSeq_ = parsedNextSeq;
    pinnedKeys_ = std::move(parsedPins);
    preservedQuestGuidanceSection_ = std::move(parsedGuidanceSection);

    knownRecords_.clear();
    for (const SavedEntry& se : parsedEntries) {
        KnownQuestRecord rec;
        rec.acceptedSeq = se.acceptedSeq;
        rec.completedSeq = se.completedSeq;
        rec.everAccepted = true;
        rec.everCompleted = se.completed || (se.completedSeq > 0);
        knownRecords_[se.questKey] = rec;
    }

    if (baselineSynced_) {
        std::unordered_map<int, SavedEntry> savedMap;
        savedMap.reserve(parsedEntries.size());
        for (const SavedEntry& se : parsedEntries) {
            savedMap[se.questKey] = se;
        }
        uint32_t maxSeq = nextSeq_ > 0 ? (nextSeq_ - 1) : 0;
        std::vector<int> validActiveKeys;
        for (QuestItemView& item : items_) {
            auto it = savedMap.find(item.questKey);
            if (it != savedMap.end()) {
                item.acceptedSeq = it->second.acceptedSeq;
                item.completedSeq = item.completed ? it->second.completedSeq : 0;
                maxSeq = std::max(maxSeq, std::max(item.acceptedSeq, item.completedSeq));
            }
            if (!item.completed) {
                validActiveKeys.push_back(item.questKey);
            }
        }
        pinnedKeys_.erase(
            std::remove_if(pinnedKeys_.begin(), pinnedKeys_.end(), [&](int k) {
                return std::find(validActiveKeys.begin(), validActiveKeys.end(), k) == validActiveKeys.end();
            }),
            pinnedKeys_.end());
        for (QuestItemView& item : items_) {
            item.pinned = !item.completed && (std::find(pinnedKeys_.begin(), pinnedKeys_.end(), item.questKey) != pinnedKeys_.end());
        }
        if (nextSeq_ <= maxSeq) {
            nextSeq_ = maxSeq == UINT32_MAX ? UINT32_MAX : (maxSeq + 1u);
        }
        if (nextSeq_ == 0) {
            nextSeq_ = 1;
        }
    } else {
        // Store placeholder items so the subsequent syncBaseline(defs) merges saved sequences.
        items_.clear();
        for (const SavedEntry& se : parsedEntries) {
            QuestItemView view;
            view.questKey = se.questKey;
            view.acceptedSeq = se.acceptedSeq;
            view.completedSeq = se.completedSeq;
            view.completed = se.completed;
            view.pinned = !se.completed && (std::find(pinnedKeys_.begin(), pinnedKeys_.end(), se.questKey) != pinnedKeys_.end());
            items_.push_back(std::move(view));
        }
    }

    return true;
}

std::vector<QuestItemView> QuestTrackerState::getItems(QuestFilterTab tab) const
{
    std::vector<QuestItemView> active;
    std::vector<QuestItemView> completed;

    for (const QuestItemView& item : items_) {
        if (item.completed) {
            completed.push_back(item);
        } else {
            active.push_back(item);
        }
    }

    if (tab == QuestFilterTab::Active) {
        sortActiveItems(active);
        return active;
    }

    if (tab == QuestFilterTab::Completed) {
        sortCompletedItems(completed);
        return completed;
    }

    if (tab == QuestFilterTab::All) {
        sortActiveItems(active);
        sortCompletedItems(completed);
        active.insert(active.end(), completed.begin(), completed.end());
        return active;
    }

    // QuestFilterTab::ByArea
    std::vector<QuestItemView> byArea = items_;
    std::sort(byArea.begin(), byArea.end(), [](const QuestItemView& a, const QuestItemView& b) {
        if (a.isCurrentCity != b.isCurrentCity) {
            return a.isCurrentCity > b.isCurrentCity;
        }
        if (a.locationMsgId != b.locationMsgId) {
            return a.locationMsgId < b.locationMsgId;
        }
        if (a.completed != b.completed) {
            return a.completed < b.completed;
        }
        if (a.pinned != b.pinned) {
            return a.pinned > b.pinned;
        }
        return a.questIndex < b.questIndex;
    });
    return byArea;
}

void QuestTrackerState::getCounts(int* outActive, int* outCompleted, int* outTotal) const
{
    int active = 0;
    int completed = 0;
    for (const QuestItemView& item : items_) {
        if (item.completed) {
            ++completed;
        } else {
            ++active;
        }
    }
    if (outActive != nullptr) {
        *outActive = active;
    }
    if (outCompleted != nullptr) {
        *outCompleted = completed;
    }
    if (outTotal != nullptr) {
        *outTotal = active + completed;
    }
}

QuestPinToggleResult QuestTrackerState::togglePin(int questKey)
{
    QuestItemView* target = nullptr;
    for (QuestItemView& item : items_) {
        if (item.questKey == questKey) {
            target = &item;
            break;
        }
    }
    if (target == nullptr || target->completed) {
        return QuestPinToggleResult::InvalidOrCompleted;
    }

    auto pinIt = std::find(pinnedKeys_.begin(), pinnedKeys_.end(), questKey);
    if (pinIt != pinnedKeys_.end()) {
        pinnedKeys_.erase(pinIt);
        target->pinned = false;
        return QuestPinToggleResult::Unpinned;
    }

    if (static_cast<int>(pinnedKeys_.size()) >= kMaxPinnedQuests) {
        return QuestPinToggleResult::LimitReached;
    }

    pinnedKeys_.push_back(questKey);
    target->pinned = true;
    return QuestPinToggleResult::Pinned;
}

bool QuestTrackerState::promotePrimaryPin(int questKey)
{
    QuestItemView* target = nullptr;
    for (QuestItemView& item : items_) {
        if (item.questKey == questKey) {
            target = &item;
            break;
        }
    }
    if (target == nullptr || target->completed) {
        return false;
    }

    auto pinIt = std::find(pinnedKeys_.begin(), pinnedKeys_.end(), questKey);
    if (pinIt != pinnedKeys_.end()) {
        if (pinIt != pinnedKeys_.begin()) {
            pinnedKeys_.erase(pinIt);
            pinnedKeys_.insert(pinnedKeys_.begin(), questKey);
        }
    } else {
        if (static_cast<int>(pinnedKeys_.size()) >= kMaxPinnedQuests) {
            pinnedKeys_.pop_back();
        }
        pinnedKeys_.insert(pinnedKeys_.begin(), questKey);
    }

    for (QuestItemView& item : items_) {
        item.pinned = !item.completed
            && (std::find(pinnedKeys_.begin(), pinnedKeys_.end(), item.questKey) != pinnedKeys_.end());
    }
    return true;
}

bool QuestTrackerState::isPinned(int questKey) const
{
    return std::find(pinnedKeys_.begin(), pinnedKeys_.end(), questKey) != pinnedKeys_.end();
}

bool QuestTrackerState::isPrimaryPin(int questKey) const
{
    return !pinnedKeys_.empty() && pinnedKeys_.front() == questKey;
}

bool QuestTrackerState::getPrimaryPinnedQuest(QuestItemView* outItem) const
{
    if (pinnedKeys_.empty()) {
        return false;
    }
    const int primaryKey = pinnedKeys_.front();
    for (const QuestItemView& item : items_) {
        if (item.questKey == primaryKey && !item.completed) {
            if (outItem != nullptr) {
                *outItem = item;
            }
            return true;
        }
    }
    return false;
}

bool QuestTrackerState::cityHasPinnedQuest(int worldAreaIdOrLocationMsgId) const
{
    if (worldAreaIdOrLocationMsgId < 0) {
        return false;
    }
    for (const QuestItemView& item : items_) {
        if (!item.pinned || item.completed) {
            continue;
        }
        if (item.locationMsgId == worldAreaIdOrLocationMsgId) {
            return true;
        }
        if (worldAreaIdOrLocationMsgId < kMapCityMessageOffset && item.locationMsgId == kMapCityMessageOffset + worldAreaIdOrLocationMsgId) {
            return true;
        }
        if (worldAreaIdOrLocationMsgId >= kMapCityMessageOffset && item.locationMsgId == worldAreaIdOrLocationMsgId - kMapCityMessageOffset) {
            return true;
        }
    }
    return false;
}

bool QuestTrackerState::cityNameHasPinnedQuest(const char* cityName) const
{
    if (cityName == nullptr || cityName[0] == '\0') {
        return false;
    }
    for (const QuestItemView& item : items_) {
        if (item.pinned && !item.completed && equalsCityNameSafe(item.locationName, cityName)) {
            return true;
        }
    }
    return false;
}

bool QuestTrackerState::popToast(QuestTransitionToast* outToast)
{
    if (toastQueue_.empty()) {
        return false;
    }
    if (outToast != nullptr) {
        *outToast = toastQueue_.front();
    }
    toastQueue_.erase(toastQueue_.begin());
    return true;
}

#if !defined(QUEST_TRACKER_LOGIC_ONLY)

namespace {

    constexpr unsigned int kQuestPollIntervalMs = 400u;

    QuestTrackerState gTrackerState;
    unsigned int gLastQuestPollMs = 0;
    uint32_t gCachedDefsGen = 0;
    std::vector<int> gCachedGvarValues;
    std::vector<int> gCachedCompletionOverrides;

    std::string resolveSlotDirFromIndex(int slotIndex)
    {
        if (slotIndex < 0) {
            return std::string();
        }
        std::string saveDat = lsgMobileSaveDatPath(slotIndex);
        size_t sep = saveDat.find_last_of("/\\");
        if (sep == std::string::npos) {
            return std::string();
        }
        return saveDat.substr(0, sep);
    }

    void resolveCurrentCity(int* outAreaId, std::string* outCityName)
    {
        int currentArea = mapGetLoadedAreaId();
        if (currentArea < 0) {
            City area = CITY_INVALID;
            if (wmGetPartyCurArea(&area) == 0 && area >= 0) {
                currentArea = static_cast<int>(area);
            }
        }
        if (outAreaId != nullptr) {
            *outAreaId = currentArea;
        }
        if (outCityName != nullptr) {
            outCityName->clear();
            if (currentArea >= 0) {
                MessageListItem item;
                item.num = kMapCityMessageOffset + currentArea;
                if (messageListGetItem(&gMapMessageList, &item) && item.text != nullptr) {
                    *outCityName = item.text;
                }
            }
        }
    }

    std::vector<QuestDefInput> buildRuntimeQuestDefs(const PipboyQuestDef* rawDefs, int rawCount)
    {
        std::vector<QuestDefInput> inputs;
        if (rawDefs == nullptr || rawCount <= 0 || gGameGlobalVars == nullptr) {
            return inputs;
        }

        int currentArea = -1;
        std::string currentCityName;
        resolveCurrentCity(&currentArea, &currentCityName);

        inputs.reserve(static_cast<size_t>(rawCount));
        MessageListItem mapMsgItem;
        for (int i = 0; i < rawCount; i++) {
            const PipboyQuestDef& raw = rawDefs[i];
            if (raw.gvar < 0 || raw.gvar >= gGameGlobalVarsLength) {
                continue;
            }
            QuestDefInput in;
            in.questKey = -1;
            in.questIndex = raw.index;
            in.locationMsgId = raw.location;
            in.descriptionMsgId = raw.description;
            in.gvar = raw.gvar;
            in.displayThreshold = raw.displayThreshold;
            in.completedThreshold = raw.completedThreshold;
            in.gvarValue = gGameGlobalVars[raw.gvar];
            in.completionOverride = questGuidanceEvalCompletionOverride(
                raw.location,
                raw.gvar,
                raw.displayThreshold,
                raw.completedThreshold);

            const char* locText = getmsg(&gMapMessageList, &mapMsgItem, raw.location);
            if (locText != nullptr) {
                in.locationName = locText;
            }
            const char* descText = messageListRepositoryGetMsg(STANDARD_MESSAGE_LIST_QUESTS, raw.description);
            if (descText != nullptr) {
                in.description = descText;
            }
            in.isCurrentCity = (currentArea >= 0 && raw.location == kMapCityMessageOffset + currentArea)
                || (!currentCityName.empty() && !in.locationName.empty() && equalsCityNameSafe(in.locationName, currentCityName.c_str()));
            inputs.push_back(std::move(in));
        }
        return inputs;
    }

    void snapshotQuestGvars(const PipboyQuestDef* rawDefs, int rawCount, uint32_t gen)
    {
        gCachedDefsGen = gen;
        gCachedGvarValues.resize(static_cast<size_t>(rawCount > 0 ? rawCount : 0));
        gCachedCompletionOverrides.resize(static_cast<size_t>(rawCount > 0 ? rawCount : 0));
        if (rawDefs == nullptr || gGameGlobalVars == nullptr) {
            return;
        }
        for (int i = 0; i < rawCount; i++) {
            int gvar = rawDefs[i].gvar;
            gCachedGvarValues[static_cast<size_t>(i)] = (gvar >= 0 && gvar < gGameGlobalVarsLength) ? gGameGlobalVars[gvar] : 0;
            gCachedCompletionOverrides[static_cast<size_t>(i)] = questGuidanceEvalCompletionOverride(
                rawDefs[i].location,
                rawDefs[i].gvar,
                rawDefs[i].displayThreshold,
                rawDefs[i].completedThreshold);
        }
    }

    void refreshCurrentCityFlags(std::vector<QuestItemView>* items)
    {
        if (items == nullptr || !gGameLoaded) {
            return;
        }
        int currentArea = -1;
        std::string currentCityName;
        resolveCurrentCity(&currentArea, &currentCityName);
        for (QuestItemView& item : *items) {
            item.isCurrentCity = (currentArea >= 0 && item.locationMsgId == kMapCityMessageOffset + currentArea)
                || (!currentCityName.empty() && !item.locationName.empty() && equalsCityNameSafe(item.locationName, currentCityName.c_str()));
        }
    }

} // namespace

void questTrackerInit()
{
    gTrackerState.reset();
    gLastQuestPollMs = 0;
    gCachedDefsGen = 0;
    gCachedGvarValues.clear();
    gCachedCompletionOverrides.clear();
}

void questTrackerReset()
{
    gTrackerState.reset();
    gLastQuestPollMs = 0;
    gCachedDefsGen = 0;
    gCachedGvarValues.clear();
    gCachedCompletionOverrides.clear();
    explorationUxClearQuestToast();
}

void questTrackerSyncBaseline(int slotIndex)
{
    if (!gGameLoaded) {
        return;
    }

    if (slotIndex >= 0) {
        gTrackerState.reset();
        std::string slotDir = resolveSlotDirFromIndex(slotIndex);
        if (!slotDir.empty()) {
            questTrackerLoadSlotMeta(slotDir);
        }
    }

    explorationUxClearQuestToast();

    int rawCount = 0;
    uint32_t gen = 0;
    const PipboyQuestDef* rawDefs = pipboyGetCachedQuestDefs(&rawCount, &gen);
    std::vector<QuestDefInput> defs = buildRuntimeQuestDefs(rawDefs, rawCount);
    gTrackerState.syncBaseline(defs);
    snapshotQuestGvars(rawDefs, rawCount, gen);
    gLastQuestPollMs = getTicks();
}

void questTrackerPollTransitions(bool forceImmediate)
{
    if (!gGameLoaded) {
        return;
    }

    if (!gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
        return;
    }

    unsigned int now = getTicks();
    if (!forceImmediate && (now - gLastQuestPollMs < kQuestPollIntervalMs)) {
        return;
    }
    gLastQuestPollMs = now;

    int rawCount = 0;
    uint32_t gen = 0;
    const PipboyQuestDef* rawDefs = pipboyGetCachedQuestDefs(&rawCount, &gen);
    if (rawDefs == nullptr || rawCount <= 0 || gGameGlobalVars == nullptr) {
        return;
    }

    // Zero-allocation fast path: skip string/map construction when neither quest GVARs nor
    // guidance completion overrides (e.g. secondary reward GVARs like GVAR 8 for Hakunin) changed.
    if (gen == gCachedDefsGen
        && static_cast<int>(gCachedGvarValues.size()) == rawCount
        && static_cast<int>(gCachedCompletionOverrides.size()) == rawCount) {
        bool anyChanged = false;
        for (int i = 0; i < rawCount; i++) {
            int gvar = rawDefs[i].gvar;
            int val = (gvar >= 0 && gvar < gGameGlobalVarsLength) ? gGameGlobalVars[gvar] : 0;
            int ov = questGuidanceEvalCompletionOverride(
                rawDefs[i].location,
                rawDefs[i].gvar,
                rawDefs[i].displayThreshold,
                rawDefs[i].completedThreshold);
            if (val != gCachedGvarValues[static_cast<size_t>(i)] || ov != gCachedCompletionOverrides[static_cast<size_t>(i)]) {
                anyChanged = true;
                break;
            }
        }
        if (!anyChanged) {
            return;
        }
    }

    std::vector<QuestDefInput> defs = buildRuntimeQuestDefs(rawDefs, rawCount);
    QuestPollResult res = gTrackerState.pollTransitions(defs);
    snapshotQuestGvars(rawDefs, rawCount, gen);

    if (settings.handheld.quest_auto_track_new
        && res.anyAccepted
        && res.firstNewlyAcceptedKey >= 0
        && gTrackerState.pinnedQuestKeys().empty()) {
        gTrackerState.promotePrimaryPin(res.firstNewlyAcceptedKey);
    }

    if (res.anyCompleted) {
        soundPlayFile("ib1p1xx1");
    } else if (res.anyAccepted) {
        soundPlayFile("pipon");
    }
}

namespace {

    bool readSlotMetaFile(const std::string& slotDirPath, std::string* outContent)
    {
        if (slotDirPath.empty() || outContent == nullptr) {
            return false;
        }
        std::string metaPath = slotDirPath + "/" + kQuestMetaFileName;
        FILE* f = std::fopen(metaPath.c_str(), "rb");
        if (f == nullptr) {
            return false;
        }
        if (std::fseek(f, 0, SEEK_END) != 0) {
            std::fclose(f);
            return false;
        }
        long sz = std::ftell(f);
        if (sz <= 0 || sz > 1024 * 1024) {
            std::fclose(f);
            return false;
        }
        std::rewind(f);
        std::string content(static_cast<size_t>(sz), '\0');
        size_t readBytes = std::fread(&content[0], 1, static_cast<size_t>(sz), f);
        std::fclose(f);
        content.resize(readBytes);
        *outContent = std::move(content);
        return true;
    }

} // namespace

bool questTrackerLoadSlotMeta(const std::string& slotDirPath)
{
    std::string content;
    if (!readSlotMetaFile(slotDirPath, &content)) {
        return false;
    }
    return gTrackerState.deserializeMetaIni(content);
}

bool questTrackerSaveSlotMeta(const std::string& slotDirPath)
{
    if (slotDirPath.empty()) {
        return false;
    }
    std::string metaPath = slotDirPath + "/" + kQuestMetaFileName;
    int playerLevel = (gGameLoaded && gDude != nullptr) ? pcGetStat(PC_STAT_LEVEL) : -1;
    std::string guidanceIni = questGuidanceSerializeMetaIni();
    return saveStorage::writeFileAtomic(metaPath, gTrackerState.serializeMetaIni(playerLevel, guidanceIni));
}

int questTrackerReadSlotPlayerLevel(int slotIndex)
{
    std::string slotDir = resolveSlotDirFromIndex(slotIndex);
    std::string content;
    if (!readSlotMetaFile(slotDir, &content)) {
        return -1;
    }
    return QuestTrackerState::parsePlayerLevelFromMetaIni(content);
}

std::string questTrackerSerializeMetaIni()
{
    int playerLevel = (gGameLoaded && gDude != nullptr) ? pcGetStat(PC_STAT_LEVEL) : -1;
    std::string guidanceIni = questGuidanceSerializeMetaIni();
    return gTrackerState.serializeMetaIni(playerLevel, guidanceIni);
}

bool questTrackerDeserializeMetaIni(const std::string& iniText)
{
    return gTrackerState.deserializeMetaIni(iniText);
}

const std::string& questTrackerGetLoadedQuestGuidanceMetaIni()
{
    return gTrackerState.preservedQuestGuidanceSection();
}

void questTrackerPushCustomToast(const std::string& text)
{
    gTrackerState.pushCustomToast(text);
}

std::vector<QuestItemView> questTrackerGetItems(QuestFilterTab tab)
{
    if (gGameLoaded && !gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    std::vector<QuestItemView> items = gTrackerState.getItems(tab);
    refreshCurrentCityFlags(&items);
    if (tab == QuestFilterTab::Active) {
        sortActiveItems(items);
    } else if (tab == QuestFilterTab::All) {
        std::vector<QuestItemView> active;
        std::vector<QuestItemView> completed;
        for (QuestItemView& item : items) {
            if (item.completed) {
                completed.push_back(std::move(item));
            } else {
                active.push_back(std::move(item));
            }
        }
        sortActiveItems(active);
        sortCompletedItems(completed);
        active.insert(active.end(), completed.begin(), completed.end());
        items = std::move(active);
    } else if (tab == QuestFilterTab::ByArea) {
        std::sort(items.begin(), items.end(), [](const QuestItemView& a, const QuestItemView& b) {
            if (a.isCurrentCity != b.isCurrentCity) {
                return a.isCurrentCity > b.isCurrentCity;
            }
            if (a.locationMsgId != b.locationMsgId) {
                return a.locationMsgId < b.locationMsgId;
            }
            if (a.completed != b.completed) {
                return a.completed < b.completed;
            }
            if (a.pinned != b.pinned) {
                return a.pinned > b.pinned;
            }
            return a.questIndex < b.questIndex;
        });
    }
    return items;
}

void questTrackerGetCounts(int* outActive, int* outCompleted, int* outTotal)
{
    if (gGameLoaded && !gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    gTrackerState.getCounts(outActive, outCompleted, outTotal);
}

QuestPinToggleResult questTrackerTogglePin(int questKey)
{
    if (gGameLoaded && !gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    return gTrackerState.togglePin(questKey);
}

bool questTrackerPromotePrimaryPin(int questKey)
{
    if (gGameLoaded && !gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    return gTrackerState.promotePrimaryPin(questKey);
}

bool questTrackerIsPinned(int questKey)
{
    return gTrackerState.isPinned(questKey);
}

bool questTrackerIsPrimaryPin(int questKey)
{
    return gTrackerState.isPrimaryPin(questKey);
}

bool questTrackerGetPrimaryPinnedQuest(QuestItemView* outItem)
{
    if (!gGameLoaded) {
        return false;
    }
    if (!gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    return gTrackerState.getPrimaryPinnedQuest(outItem);
}

bool questTrackerCityHasPinnedQuest(int worldAreaIdOrLocationMsgId)
{
    if (!gGameLoaded) {
        return false;
    }
    if (!gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    if (gTrackerState.cityHasPinnedQuest(worldAreaIdOrLocationMsgId)) {
        return true;
    }
    if (cityIsValid(worldAreaIdOrLocationMsgId)) {
        MessageListItem item;
        item.num = kMapCityMessageOffset + worldAreaIdOrLocationMsgId;
        if (messageListGetItem(&gMapMessageList, &item) && item.text != nullptr) {
            return gTrackerState.cityNameHasPinnedQuest(item.text);
        }
    }
    return false;
}

bool questTrackerCityNameHasPinnedQuest(const char* cityName)
{
    if (!gGameLoaded) {
        return false;
    }
    if (!gTrackerState.isBaselineSynced()) {
        questTrackerSyncBaseline(-1);
    }
    return gTrackerState.cityNameHasPinnedQuest(cityName);
}

bool questTrackerPopToast(QuestTransitionToast* outToast)
{
    return gTrackerState.popToast(outToast);
}

#endif // !defined(QUEST_TRACKER_LOGIC_ONLY)

} // namespace fallout
