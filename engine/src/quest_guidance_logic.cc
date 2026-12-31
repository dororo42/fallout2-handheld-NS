#include "quest_guidance_logic.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace fallout {

int questGuidanceDecideCompletionOverride(bool hasCompletedCond, bool completedMatched, bool hasFailedCond, bool failedMatched)
{
    if (hasCompletedCond && completedMatched) {
        return 1;
    }
    if (hasFailedCond && failedMatched) {
        return 2;
    }
    if (!hasCompletedCond) {
        return 0;
    }
    return -1;
}

namespace {

    constexpr int32_t kInfCost = 1000000000;
    constexpr int kMaxMapIdHardLimit = 4096;
    constexpr int kHexGridWidth = 200;
    constexpr int kHexGridSize = 40000;
    constexpr int kInvalidTileDistance = 1000000;

    unsigned char asciiLower(unsigned char c)
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
    }

    bool equalsIgnoreCaseAscii(const char* a, const char* b)
    {
        if (a == nullptr || b == nullptr) {
            return false;
        }
        while (*a != '\0' && *b != '\0') {
            if (asciiLower(static_cast<unsigned char>(*a)) != asciiLower(static_cast<unsigned char>(*b))) {
                return false;
            }
            ++a;
            ++b;
        }
        return *a == '\0' && *b == '\0';
    }

    std::string trimCopy(const std::string& s)
    {
        size_t start = 0;
        while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
            ++start;
        }
        size_t end = s.size();
        while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
            --end;
        }
        return s.substr(start, end - start);
    }

    std::string stripCommentAndTrim(const std::string& line)
    {
        size_t cut = line.size();
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[i] == ';' || line[i] == '#') {
                cut = i;
                break;
            }
        }
        return trimCopy(line.substr(0, cut));
    }

    std::string toLowerAscii(const std::string& s)
    {
        std::string out = s;
        for (char& c : out) {
            c = static_cast<char>(asciiLower(static_cast<unsigned char>(c)));
        }
        return out;
    }

    bool parseSignedInt32Strict(const std::string& raw, int32_t* out)
    {
        std::string s = trimCopy(raw);
        if (s.empty() || out == nullptr) {
            return false;
        }
        size_t i = 0;
        bool neg = false;
        if (s[i] == '-') {
            neg = true;
            ++i;
        } else if (s[i] == '+') {
            ++i;
        }
        if (i >= s.size()) {
            return false;
        }

        uint64_t acc = 0;
        uint64_t limit = neg ? 2147483648ULL : 2147483647ULL;

        if (s.size() - i >= 2 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
            if (neg) {
                return false;
            }
            i += 2;
            if (i >= s.size()) {
                return false;
            }
            for (; i < s.size(); ++i) {
                unsigned char c = static_cast<unsigned char>(s[i]);
                uint64_t digit = 0;
                if (c >= '0' && c <= '9') {
                    digit = static_cast<uint64_t>(c - '0');
                } else if (c >= 'a' && c <= 'f') {
                    digit = static_cast<uint64_t>(10 + (c - 'a'));
                } else if (c >= 'A' && c <= 'F') {
                    digit = static_cast<uint64_t>(10 + (c - 'A'));
                } else {
                    return false;
                }
                if (acc > (0xFFFFFFFFULL - digit) / 16ULL) {
                    return false;
                }
                acc = acc * 16ULL + digit;
            }
            *out = static_cast<int32_t>(static_cast<uint32_t>(acc));
            return true;
        }

        for (; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < '0' || c > '9') {
                return false;
            }
            uint64_t digit = static_cast<uint64_t>(c - '0');
            if (acc > (limit - digit) / 10ULL) {
                return false;
            }
            acc = acc * 10ULL + digit;
        }

        if (neg) {
            if (acc == 2147483648ULL) {
                *out = std::numeric_limits<int32_t>::min();
            } else {
                *out = -static_cast<int32_t>(acc);
            }
        } else {
            *out = static_cast<int32_t>(acc);
        }
        return true;
    }

    bool parseBoolFlagStrict(const std::string& raw, bool* out)
    {
        std::string s = toLowerAscii(trimCopy(raw));
        if (s == "1" || s == "true" || s == "yes") {
            *out = true;
            return true;
        }
        if (s == "0" || s == "false" || s == "no") {
            *out = false;
            return true;
        }
        return false;
    }

    bool parseUint32Strict(const std::string& raw, uint32_t* out)
    {
        std::string s = trimCopy(raw);
        if (s.empty() || out == nullptr) {
            return false;
        }
        size_t i = 0;
        if (s[i] == '+') {
            ++i;
        }
        if (i >= s.size()) {
            return false;
        }
        uint64_t acc = 0;
        for (; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < '0' || c > '9') {
                return false;
            }
            uint64_t d = static_cast<uint64_t>(c - '0');
            if (acc > (0xFFFFFFFFULL - d) / 10ULL) {
                return false;
            }
            acc = acc * 10ULL + d;
        }
        *out = static_cast<uint32_t>(acc);
        return true;
    }

    // ========================================================================
    // Condition Expression Recursive-Descent Compiler
    // ========================================================================

    class ExprParser {
    public:
        ExprParser(const std::string& input, std::vector<ExprNode>* pool)
            : input_(input)
            , pool_(pool)
            , startPoolSize_(pool != nullptr ? pool->size() : 0)
        {
        }

        ExprRef parse(std::string* errorOut)
        {
            if (pool_ == nullptr) {
                return setError("null expression pool", errorOut);
            }
            if (input_.size() > kQuestMaxExprLength) {
                return setError("expression length limit exceeded", errorOut);
            }
            skipWs();
            if (pos_ >= input_.size()) {
                ExprRef emptyRef;
                emptyRef.root = -1;
                emptyRef.empty = true;
                emptyRef.valid = true;
                return emptyRef;
            }

            int32_t root = parseOr(0);
            if (failed_) {
                return rollback(errorOut);
            }
            skipWs();
            if (pos_ < input_.size()) {
                fail("unexpected trailing characters");
                return rollback(errorOut);
            }

            ExprRef ref;
            ref.root = root;
            ref.empty = false;
            ref.valid = true;
            return ref;
        }

    private:
        ExprRef setError(const char* msg, std::string* errorOut)
        {
            if (errorOut != nullptr) {
                *errorOut = msg;
            }
            ExprRef bad;
            bad.root = -1;
            bad.empty = false;
            bad.valid = false;
            return bad;
        }

        ExprRef rollback(std::string* errorOut)
        {
            if (pool_ != nullptr && pool_->size() > startPoolSize_) {
                pool_->resize(startPoolSize_);
            }
            if (errorOut != nullptr) {
                *errorOut = error_;
            }
            ExprRef bad;
            bad.root = -1;
            bad.empty = false;
            bad.valid = false;
            return bad;
        }

        void fail(const char* msg)
        {
            if (!failed_) {
                failed_ = true;
                error_ = msg;
            }
        }

        void skipWs()
        {
            while (pos_ < input_.size()) {
                char c = input_[pos_];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    ++pos_;
                } else {
                    break;
                }
            }
        }

        int32_t emitNode(const ExprNode& node)
        {
            if (failed_) {
                return -1;
            }
            if (pool_->size() - startPoolSize_ >= static_cast<size_t>(kQuestMaxExprNodes)) {
                fail("expression node limit exceeded");
                return -1;
            }
            int32_t idx = static_cast<int32_t>(pool_->size());
            pool_->push_back(node);
            return idx;
        }

        int32_t parseOr(int depth)
        {
            if (failed_) {
                return -1;
            }
            if (depth > kQuestMaxExprDepth) {
                fail("expression nesting depth exceeded");
                return -1;
            }
            int32_t lhs = parseAnd(depth + 1);
            while (!failed_) {
                skipWs();
                if (pos_ < input_.size() && input_[pos_] == '|') {
                    // Reject '||' as invalid syntax.
                    if (pos_ + 1 < input_.size() && input_[pos_ + 1] == '|') {
                        fail("unexpected '||' operator (use single '|')");
                        return -1;
                    }
                    ++pos_;
                    int32_t rhs = parseAnd(depth + 1);
                    if (failed_) {
                        return -1;
                    }
                    ExprNode n;
                    n.kind = ExprNodeKind::Or;
                    n.left = lhs;
                    n.right = rhs;
                    lhs = emitNode(n);
                } else {
                    break;
                }
            }
            return lhs;
        }

        int32_t parseAnd(int depth)
        {
            if (failed_) {
                return -1;
            }
            if (depth > kQuestMaxExprDepth) {
                fail("expression nesting depth exceeded");
                return -1;
            }
            int32_t lhs = parseUnary(depth + 1);
            while (!failed_) {
                skipWs();
                if (pos_ < input_.size() && input_[pos_] == '&') {
                    // Reject '&&' as invalid syntax.
                    if (pos_ + 1 < input_.size() && input_[pos_ + 1] == '&') {
                        fail("unexpected '&&' operator (use single '&')");
                        return -1;
                    }
                    ++pos_;
                    int32_t rhs = parseUnary(depth + 1);
                    if (failed_) {
                        return -1;
                    }
                    ExprNode n;
                    n.kind = ExprNodeKind::And;
                    n.left = lhs;
                    n.right = rhs;
                    lhs = emitNode(n);
                } else {
                    break;
                }
            }
            return lhs;
        }

        int32_t parseUnary(int depth)
        {
            if (failed_) {
                return -1;
            }
            if (depth > kQuestMaxExprDepth) {
                fail("expression nesting depth exceeded");
                return -1;
            }
            skipWs();
            if (pos_ < input_.size() && input_[pos_] == '!') {
                ++pos_;
                int32_t child = parseUnary(depth + 1);
                if (failed_) {
                    return -1;
                }
                ExprNode n;
                n.kind = ExprNodeKind::Not;
                n.left = child;
                return emitNode(n);
            }
            if (pos_ < input_.size() && input_[pos_] == '(') {
                ++pos_;
                int32_t inner = parseOr(depth + 1);
                if (failed_) {
                    return -1;
                }
                skipWs();
                if (pos_ >= input_.size() || input_[pos_] != ')') {
                    fail("missing closing ')'");
                    return -1;
                }
                ++pos_;
                return inner;
            }
            return parseAtom();
        }

        bool readIdent(std::string* out)
        {
            skipWs();
            size_t start = pos_;
            while (pos_ < input_.size()) {
                unsigned char c = static_cast<unsigned char>(input_[pos_]);
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
                    ++pos_;
                } else {
                    break;
                }
            }
            if (pos_ == start) {
                return false;
            }
            *out = toLowerAscii(input_.substr(start, pos_ - start));
            return true;
        }

        bool consumeChar(char expected)
        {
            skipWs();
            if (pos_ < input_.size() && input_[pos_] == expected) {
                ++pos_;
                return true;
            }
            return false;
        }

        bool parseSignedInt32Token(int32_t* out)
        {
            skipWs();
            size_t start = pos_;
            bool neg = false;
            if (pos_ < input_.size() && (input_[pos_] == '-' || input_[pos_] == '+')) {
                neg = (input_[pos_] == '-');
                ++pos_;
            }
            if (pos_ >= input_.size()) {
                return false;
            }
            // Hex literal (non-negative)
            if (!neg && pos_ + 1 < input_.size() && input_[pos_] == '0'
                && (input_[pos_ + 1] == 'x' || input_[pos_ + 1] == 'X')) {
                pos_ += 2;
                size_t hexStart = pos_;
                uint64_t acc = 0;
                while (pos_ < input_.size()) {
                    unsigned char c = static_cast<unsigned char>(input_[pos_]);
                    uint64_t digit = 0;
                    if (c >= '0' && c <= '9') {
                        digit = static_cast<uint64_t>(c - '0');
                    } else if (c >= 'a' && c <= 'f') {
                        digit = static_cast<uint64_t>(10 + (c - 'a'));
                    } else if (c >= 'A' && c <= 'F') {
                        digit = static_cast<uint64_t>(10 + (c - 'A'));
                    } else {
                        break;
                    }
                    if (acc > (0xFFFFFFFFULL - digit) / 16ULL) {
                        return false;
                    }
                    acc = acc * 16ULL + digit;
                    ++pos_;
                }
                if (pos_ == hexStart) {
                    return false;
                }
                *out = static_cast<int32_t>(static_cast<uint32_t>(acc));
                return true;
            }

            size_t digStart = pos_;
            uint64_t acc = 0;
            uint64_t limit = neg ? 2147483648ULL : 2147483647ULL;
            while (pos_ < input_.size()) {
                unsigned char c = static_cast<unsigned char>(input_[pos_]);
                if (c < '0' || c > '9') {
                    break;
                }
                uint64_t digit = static_cast<uint64_t>(c - '0');
                if (acc > (limit - digit) / 10ULL) {
                    return false;
                }
                acc = acc * 10ULL + digit;
                ++pos_;
            }
            if (pos_ == digStart) {
                pos_ = start;
                return false;
            }
            if (neg) {
                if (acc == 2147483648ULL) {
                    *out = std::numeric_limits<int32_t>::min();
                } else {
                    *out = -static_cast<int32_t>(acc);
                }
            } else {
                *out = static_cast<int32_t>(acc);
            }
            return true;
        }

        bool parseUint32MaskToken(uint32_t* out)
        {
            skipWs();
            if (pos_ >= input_.size()) {
                return false;
            }
            if (input_[pos_] == '-') {
                return false;
            }
            if (input_[pos_] == '+') {
                ++pos_;
            }
            if (pos_ + 1 < input_.size() && input_[pos_] == '0'
                && (input_[pos_ + 1] == 'x' || input_[pos_ + 1] == 'X')) {
                pos_ += 2;
                size_t hexStart = pos_;
                uint64_t acc = 0;
                while (pos_ < input_.size()) {
                    unsigned char c = static_cast<unsigned char>(input_[pos_]);
                    uint64_t digit = 0;
                    if (c >= '0' && c <= '9') {
                        digit = static_cast<uint64_t>(c - '0');
                    } else if (c >= 'a' && c <= 'f') {
                        digit = static_cast<uint64_t>(10 + (c - 'a'));
                    } else if (c >= 'A' && c <= 'F') {
                        digit = static_cast<uint64_t>(10 + (c - 'A'));
                    } else {
                        break;
                    }
                    if (acc > (0xFFFFFFFFULL - digit) / 16ULL) {
                        return false;
                    }
                    acc = acc * 16ULL + digit;
                    ++pos_;
                }
                if (pos_ == hexStart) {
                    return false;
                }
                *out = static_cast<uint32_t>(acc);
                return true;
            }

            size_t digStart = pos_;
            uint64_t acc = 0;
            while (pos_ < input_.size()) {
                unsigned char c = static_cast<unsigned char>(input_[pos_]);
                if (c < '0' || c > '9') {
                    break;
                }
                uint64_t digit = static_cast<uint64_t>(c - '0');
                if (acc > (0xFFFFFFFFULL - digit) / 10ULL) {
                    return false;
                }
                acc = acc * 10ULL + digit;
                ++pos_;
            }
            if (pos_ == digStart) {
                return false;
            }
            *out = static_cast<uint32_t>(acc);
            return true;
        }

        bool tryParseCmpOp(ExprCmpOp* outOp)
        {
            skipWs();
            if (pos_ >= input_.size()) {
                return false;
            }
            char c0 = input_[pos_];
            char c1 = (pos_ + 1 < input_.size()) ? input_[pos_ + 1] : '\0';
            if (c0 == '=' && c1 == '=') {
                pos_ += 2;
                *outOp = ExprCmpOp::Eq;
                return true;
            }
            if (c0 == '!' && c1 == '=') {
                pos_ += 2;
                *outOp = ExprCmpOp::Ne;
                return true;
            }
            if (c0 == '>' && c1 == '=') {
                pos_ += 2;
                *outOp = ExprCmpOp::Ge;
                return true;
            }
            if (c0 == '<' && c1 == '=') {
                pos_ += 2;
                *outOp = ExprCmpOp::Le;
                return true;
            }
            if (c0 == '>') {
                ++pos_;
                *outOp = ExprCmpOp::Gt;
                return true;
            }
            if (c0 == '<') {
                ++pos_;
                *outOp = ExprCmpOp::Lt;
                return true;
            }
            return false;
        }

        int32_t parseSingleIntArg()
        {
            if (!consumeChar('(')) {
                fail("expected '('");
                return 0;
            }
            int32_t v = 0;
            if (!parseSignedInt32Token(&v)) {
                fail("expected integer argument");
                return 0;
            }
            if (!consumeChar(')')) {
                fail("expected ')'");
                return 0;
            }
            return v;
        }

        int32_t parseBitPredicate(ExprValueSource src, bool negate)
        {
            if (!consumeChar('(')) {
                fail("expected '(' for bit predicate");
                return -1;
            }
            int32_t varIdx = 0;
            if (!parseSignedInt32Token(&varIdx) || varIdx < 0) {
                fail("expected non-negative var index in bit predicate");
                return -1;
            }
            if (!consumeChar(',')) {
                fail("expected ',' in bit predicate");
                return -1;
            }
            uint32_t mask = 0;
            if (!parseUint32MaskToken(&mask)) {
                fail("expected valid 32-bit bitmask");
                return -1;
            }
            if (!consumeChar(')')) {
                fail("expected ')' after bitmask");
                return -1;
            }
            ExprNode n;
            n.kind = ExprNodeKind::BitTest;
            n.source = src;
            n.flag = negate;
            n.arg = varIdx;
            n.bitMask = mask;
            return emitNode(n);
        }

        int32_t parseCompareTail(ExprValueSource src, int32_t arg, bool allowBareTruthy)
        {
            ExprCmpOp op = ExprCmpOp::Ne;
            if (!tryParseCmpOp(&op)) {
                if (allowBareTruthy) {
                    ExprNode n;
                    n.kind = ExprNodeKind::Compare;
                    n.source = src;
                    n.cmpOp = ExprCmpOp::Ne;
                    n.arg = arg;
                    n.rhsValue = 0;
                    return emitNode(n);
                }
                fail("expected comparison operator (==, !=, >=, <=, >, <)");
                return -1;
            }
            int32_t rhs = 0;
            if (!parseSignedInt32Token(&rhs)) {
                fail("expected integer RHS in comparison");
                return -1;
            }
            ExprNode n;
            n.kind = ExprNodeKind::Compare;
            n.source = src;
            n.cmpOp = op;
            n.arg = arg;
            n.rhsValue = rhs;
            return emitNode(n);
        }

        int32_t parseAtom()
        {
            std::string ident;
            if (!readIdent(&ident)) {
                fail("expected predicate identifier");
                return -1;
            }

            // Boolean / NPC predicates
            if (ident == "true") {
                ExprNode n;
                n.kind = ExprNodeKind::ConstBool;
                n.flag = true;
                return emitNode(n);
            }
            if (ident == "false") {
                ExprNode n;
                n.kind = ExprNodeKind::ConstBool;
                n.flag = false;
                return emitNode(n);
            }
            if (ident == "npc_alive") {
                ExprNode n;
                n.kind = ExprNodeKind::NpcAlive;
                return emitNode(n);
            }

            // Location predicates
            if (ident == "map_is") {
                int32_t mapId = parseSingleIntArg();
                if (failed_) {
                    return -1;
                }
                ExprNode n;
                n.kind = ExprNodeKind::MapIs;
                n.arg = mapId;
                return emitNode(n);
            }
            if (ident == "elev_is") {
                int32_t elev = parseSingleIntArg();
                if (failed_) {
                    return -1;
                }
                ExprNode n;
                n.kind = ExprNodeKind::ElevIs;
                n.arg = elev;
                return emitNode(n);
            }

            // Bitmask predicates
            if (ident == "gvar_bit") return parseBitPredicate(ExprValueSource::Gvar, false);
            if (ident == "gvar_nbit") return parseBitPredicate(ExprValueSource::Gvar, true);
            if (ident == "mvar_bit") return parseBitPredicate(ExprValueSource::Mvar, false);
            if (ident == "mvar_nbit") return parseBitPredicate(ExprValueSource::Mvar, true);
            if (ident == "lvar_bit") return parseBitPredicate(ExprValueSource::Lvar, false);
            if (ident == "lvar_nbit") return parseBitPredicate(ExprValueSource::Lvar, true);

            // Parameterized value sources
            if (ident == "gvar") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Gvar, arg, false);
            }
            if (ident == "mvar") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Mvar, arg, false);
            }
            if (ident == "lvar") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Lvar, arg, false);
            }
            if (ident == "stat") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Stat, arg, false);
            }
            if (ident == "skill") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Skill, arg, false);
            }
            if (ident == "item") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Item, arg, false);
            }
            if (ident == "party_item") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::PartyItem, arg, false);
            }
            if (ident == "perk") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::Perk, arg, false);
            }
            if (ident == "area_known") {
                int32_t arg = parseSingleIntArg();
                return failed_ ? -1 : parseCompareTail(ExprValueSource::AreaKnown, arg, true);
            }

            // Parameterless value sources
            if (ident == "level") {
                return parseCompareTail(ExprValueSource::Level, 0, false);
            }
            if (ident == "karma") {
                return parseCompareTail(ExprValueSource::Karma, 0, false);
            }
            if (ident == "time_hour") {
                return parseCompareTail(ExprValueSource::TimeHour, 0, false);
            }

            fail("unknown predicate identifier");
            return -1;
        }

        const std::string& input_;
        std::vector<ExprNode>* pool_;
        size_t startPoolSize_;
        size_t pos_ = 0;
        bool failed_ = false;
        std::string error_;
    };

    int readValueSource(ExprValueSource src, int32_t arg, const QuestEvalContext& ctx)
    {
        switch (src) {
        case ExprValueSource::Gvar:
            return ctx.getGvar(arg);
        case ExprValueSource::Mvar:
            return ctx.getMvar(arg);
        case ExprValueSource::Lvar:
            return ctx.getLvar(ctx.subjectObjectId, arg);
        case ExprValueSource::Stat:
            return ctx.getStat(arg);
        case ExprValueSource::Skill:
            return ctx.getSkill(arg);
        case ExprValueSource::Item:
            return ctx.getItemCount(arg);
        case ExprValueSource::PartyItem:
            return ctx.getPartyItemCount(arg);
        case ExprValueSource::Perk:
            return ctx.getPerkRank(arg);
        case ExprValueSource::Level:
            return ctx.getLevel();
        case ExprValueSource::Karma:
            return ctx.getKarma();
        case ExprValueSource::TimeHour:
            return ctx.getTimeHour();
        case ExprValueSource::AreaKnown:
            return ctx.isAreaKnown(arg) ? 1 : 0;
        }
        return 0;
    }

    bool evalCompareOp(ExprCmpOp op, int lhs, int32_t rhs)
    {
        switch (op) {
        case ExprCmpOp::Eq: return lhs == rhs;
        case ExprCmpOp::Ne: return lhs != rhs;
        case ExprCmpOp::Ge: return lhs >= rhs;
        case ExprCmpOp::Le: return lhs <= rhs;
        case ExprCmpOp::Gt: return lhs > rhs;
        case ExprCmpOp::Lt: return lhs < rhs;
        }
        return false;
    }

    bool evalNodeRec(
        const std::vector<ExprNode>& pool,
        int32_t idx,
        const QuestEvalContext& ctx,
        int depth)
    {
        if (depth > kQuestMaxExprDepth || idx < 0 || static_cast<size_t>(idx) >= pool.size()) {
            return false;
        }
        const ExprNode& n = pool[static_cast<size_t>(idx)];
        switch (n.kind) {
        case ExprNodeKind::ConstBool:
            return n.flag;
        case ExprNodeKind::Not:
            return !evalNodeRec(pool, n.left, ctx, depth + 1);
        case ExprNodeKind::And:
            if (!evalNodeRec(pool, n.left, ctx, depth + 1)) {
                return false;
            }
            return evalNodeRec(pool, n.right, ctx, depth + 1);
        case ExprNodeKind::Or:
            if (evalNodeRec(pool, n.left, ctx, depth + 1)) {
                return true;
            }
            return evalNodeRec(pool, n.right, ctx, depth + 1);
        case ExprNodeKind::Compare: {
            int v = readValueSource(n.source, n.arg, ctx);
            return evalCompareOp(n.cmpOp, v, n.rhsValue);
        }
        case ExprNodeKind::BitTest: {
            uint32_t bits = static_cast<uint32_t>(readValueSource(n.source, n.arg, ctx));
            bool set = (bits & n.bitMask) != 0u;
            return n.flag ? !set : set;
        }
        case ExprNodeKind::MapIs:
            return ctx.currentMap == n.arg;
        case ExprNodeKind::ElevIs:
            return ctx.currentElev == n.arg;
        case ExprNodeKind::NpcAlive:
            return ctx.subjectAlive;
        }
        return false;
    }

    // Min-heap comparator for std::push_heap / std::pop_heap (returns true if a has LOWER priority than b).
    struct RouteHeapGreater {
        bool operator()(const RouteScratch::HeapItem& a, const RouteScratch::HeapItem& b) const
        {
            if (a.cost != b.cost) {
                return a.cost > b.cost;
            }
            if (a.hops != b.hops) {
                return a.hops > b.hops;
            }
            return a.node > b.node;
        }
    };

    bool parseStageKeyPrefix(const std::string& key, int* outStageNum, std::string* outField)
    {
        if (key.size() < 7 || key.compare(0, 5, "stage") != 0) {
            return false;
        }
        size_t pos = 5;
        uint64_t num = 0;
        size_t digStart = pos;
        while (pos < key.size() && key[pos] >= '0' && key[pos] <= '9') {
            uint64_t d = static_cast<uint64_t>(key[pos] - '0');
            if (num > 10000ULL) {
                return false;
            }
            num = num * 10ULL + d;
            ++pos;
        }
        if (pos == digStart || num == 0 || pos >= key.size() || key[pos] != '_') {
            return false;
        }
        *outStageNum = static_cast<int>(num);
        *outField = key.substr(pos + 1);
        return !outField->empty();
    }

    QuestStageDef* findOrAddStage(QuestDef* q, int stageNum)
    {
        for (QuestStageDef& s : q->stages) {
            if (s.stageNumber == stageNum) {
                return &s;
            }
        }
        QuestStageDef s;
        s.stageNumber = stageNum;
        q->stages.push_back(s);
        return &q->stages.back();
    }

    bool questMatchesPrimarySelector(const QuestDef& q, const PrimaryQuestSelector& sel)
    {
        if (!sel.active) {
            return false;
        }
        if (sel.locationMsgId >= 0 && q.locationMsgId != sel.locationMsgId) {
            return false;
        }
        if (sel.gvar >= 0 && q.gvar != sel.gvar) {
            return false;
        }
        if (sel.displayVal >= 0 && q.displayVal != sel.displayVal) {
            return false;
        }
        if (sel.completedVal >= 0 && q.completedVal != sel.completedVal) {
            return false;
        }
        return true;
    }

} // namespace

// ============================================================================
// Enum & Utility Helpers
// ============================================================================

int overheadMarkerPriority(OverheadMarkerKind kind)
{
    switch (kind) {
    case OverheadMarkerKind::TrackedTurnInGold: return 5;
    case OverheadMarkerKind::TurnInGoldQuestion: return 4;
    case OverheadMarkerKind::AvailableAmberExclaim: return 3;
    case OverheadMarkerKind::TrackedTargetDiamond: return 2;
    case OverheadMarkerKind::InProgressSilverQuestion: return 1;
    case OverheadMarkerKind::None: return 0;
    }
    return 0;
}

OverheadMarkerKind mergeOverheadMarker(OverheadMarkerKind current, OverheadMarkerKind candidate)
{
    return overheadMarkerPriority(candidate) > overheadMarkerPriority(current) ? candidate : current;
}

const char* overheadMarkerKindName(OverheadMarkerKind kind)
{
    switch (kind) {
    case OverheadMarkerKind::None: return "None";
    case OverheadMarkerKind::InProgressSilverQuestion: return "InProgressSilverQuestion";
    case OverheadMarkerKind::TrackedTargetDiamond: return "TrackedTargetDiamond";
    case OverheadMarkerKind::AvailableAmberExclaim: return "AvailableAmberExclaim";
    case OverheadMarkerKind::TurnInGoldQuestion: return "TurnInGoldQuestion";
    case OverheadMarkerKind::TrackedTurnInGold: return "TrackedTurnInGold";
    }
    return "None";
}

bool parseOverheadMarkerKind(const std::string& name, OverheadMarkerKind* out)
{
    if (out == nullptr) {
        return false;
    }
    std::string k = toLowerAscii(trimCopy(name));
    if (k == "none") { *out = OverheadMarkerKind::None; return true; }
    if (k == "inprogresssilverquestion") { *out = OverheadMarkerKind::InProgressSilverQuestion; return true; }
    if (k == "trackedtargetdiamond") { *out = OverheadMarkerKind::TrackedTargetDiamond; return true; }
    if (k == "availableamberexclaim") { *out = OverheadMarkerKind::AvailableAmberExclaim; return true; }
    if (k == "turningoldquestion") { *out = OverheadMarkerKind::TurnInGoldQuestion; return true; }
    if (k == "trackedturningold") { *out = OverheadMarkerKind::TrackedTurnInGold; return true; }
    return false;
}

const char* portalEdgeKindName(PortalEdgeKind kind)
{
    switch (kind) {
    case PortalEdgeKind::ExitGrid: return "ExitGrid";
    case PortalEdgeKind::Stairs: return "Stairs";
    case PortalEdgeKind::LadderUp: return "LadderUp";
    case PortalEdgeKind::LadderDown: return "LadderDown";
    case PortalEdgeKind::Elevator: return "Elevator";
    case PortalEdgeKind::ScriptPortal: return "ScriptPortal";
    case PortalEdgeKind::WorldmapExit: return "WorldmapExit";
    }
    return "ExitGrid";
}

bool parsePortalEdgeKind(const std::string& name, PortalEdgeKind* out)
{
    if (out == nullptr) {
        return false;
    }
    std::string k = toLowerAscii(trimCopy(name));
    if (k == "exitgrid" || k == "0") { *out = PortalEdgeKind::ExitGrid; return true; }
    if (k == "stairs" || k == "1") { *out = PortalEdgeKind::Stairs; return true; }
    if (k == "ladderup" || k == "2") { *out = PortalEdgeKind::LadderUp; return true; }
    if (k == "ladderdown" || k == "3") { *out = PortalEdgeKind::LadderDown; return true; }
    if (k == "elevator" || k == "4") { *out = PortalEdgeKind::Elevator; return true; }
    if (k == "scriptportal" || k == "5") { *out = PortalEdgeKind::ScriptPortal; return true; }
    if (k == "worldmapexit" || k == "6") { *out = PortalEdgeKind::WorldmapExit; return true; }
    return false;
}

const char* questStageModeName(QuestStageMode mode)
{
    switch (mode) {
    case QuestStageMode::Exact: return "exact";
    case QuestStageMode::MultiTarget: return "multi_target";
    case QuestStageMode::Radius: return "radius";
    }
    return "exact";
}

bool parseQuestStageMode(const std::string& name, QuestStageMode* out)
{
    if (out == nullptr) {
        return false;
    }
    std::string k = toLowerAscii(trimCopy(name));
    if (k == "exact") { *out = QuestStageMode::Exact; return true; }
    if (k == "multi_target" || k == "multitarget") { *out = QuestStageMode::MultiTarget; return true; }
    if (k == "radius") { *out = QuestStageMode::Radius; return true; }
    return false;
}

const char* questLifecycleStateName(QuestLifecycleState state)
{
    switch (state) {
    case QuestLifecycleState::Hidden: return "Hidden";
    case QuestLifecycleState::Available: return "Available";
    case QuestLifecycleState::ActiveStage: return "ActiveStage";
    case QuestLifecycleState::Failed: return "Failed";
    case QuestLifecycleState::Completed: return "Completed";
    }
    return "Hidden";
}

bool parseQuestLifecycleState(const std::string& name, QuestLifecycleState* out)
{
    if (out == nullptr) {
        return false;
    }
    std::string k = toLowerAscii(trimCopy(name));
    if (k == "hidden") { *out = QuestLifecycleState::Hidden; return true; }
    if (k == "available") { *out = QuestLifecycleState::Available; return true; }
    if (k == "activestage") { *out = QuestLifecycleState::ActiveStage; return true; }
    if (k == "failed") { *out = QuestLifecycleState::Failed; return true; }
    if (k == "completed") { *out = QuestLifecycleState::Completed; return true; }
    return false;
}

const char* routeStatusName(RouteStatus status)
{
    switch (status) {
    case RouteStatus::None: return "None";
    case RouteStatus::DirectTarget: return "DirectTarget";
    case RouteStatus::MultiTarget: return "MultiTarget";
    case RouteStatus::RadiusZone: return "RadiusZone";
    case RouteStatus::PortalHop: return "PortalHop";
    case RouteStatus::WorldmapExit: return "WorldmapExit";
    case RouteStatus::Unreachable: return "Unreachable";
    }
    return "None";
}

bool parseRouteStatus(const std::string& name, RouteStatus* out)
{
    if (out == nullptr) {
        return false;
    }
    std::string k = toLowerAscii(trimCopy(name));
    if (k == "none") { *out = RouteStatus::None; return true; }
    if (k == "directtarget") { *out = RouteStatus::DirectTarget; return true; }
    if (k == "multitarget") { *out = RouteStatus::MultiTarget; return true; }
    if (k == "radiuszone") { *out = RouteStatus::RadiusZone; return true; }
    if (k == "portalhop") { *out = RouteStatus::PortalHop; return true; }
    if (k == "worldmapexit") { *out = RouteStatus::WorldmapExit; return true; }
    if (k == "unreachable") { *out = RouteStatus::Unreachable; return true; }
    return false;
}

const char* questGuidanceProfileName(QuestGuidanceProfile profile)
{
    switch (profile) {
    case QuestGuidanceProfile::Unsupported: return "unsupported";
    case QuestGuidanceProfile::Fo2Vanilla: return "vanilla";
    case QuestGuidanceProfile::Fo2Hf162dRpu: return "hf162d";
    }
    return "unsupported";
}

bool parseQuestGuidanceProfile(const std::string& name, QuestGuidanceProfile* out)
{
    if (out == nullptr) {
        return false;
    }
    std::string k = toLowerAscii(trimCopy(name));
    if (k == "unsupported" || k == "other" || k == "none") {
        *out = QuestGuidanceProfile::Unsupported;
        return true;
    }
    if (k == "vanilla" || k == "fo2vanilla") {
        *out = QuestGuidanceProfile::Fo2Vanilla;
        return true;
    }
    if (k == "hf162d" || k == "rpu" || k == "fo2hf162drpu") {
        *out = QuestGuidanceProfile::Fo2Hf162dRpu;
        return true;
    }
    return false;
}

QuestGuidanceMode questGuidanceModeFromInt(int mode)
{
    switch (mode) {
    case 0: return QuestGuidanceMode::ProgressiveExplorer;
    case 1: return QuestGuidanceMode::ModernCrpg;
    case 2: return QuestGuidanceMode::ClassicGuided;
    case 3: return QuestGuidanceMode::Off;
    default:
        return (mode < 0) ? QuestGuidanceMode::ProgressiveExplorer : QuestGuidanceMode::Off;
    }
}

const char* questGuidanceModeName(QuestGuidanceMode mode)
{
    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer: return "progressive_explorer";
    case QuestGuidanceMode::ModernCrpg: return "modern_crpg";
    case QuestGuidanceMode::ClassicGuided: return "classic_guided";
    case QuestGuidanceMode::Off: return "off";
    }
    return "progressive_explorer";
}

bool questShouldShowWorldNpcMarker(
    QuestGuidanceMode mode,
    OverheadMarkerKind kind,
    int questHintTier,
    bool isPrimaryQuest,
    bool sensePulseActive,
    float* outAlphaMult)
{
    if (outAlphaMult != nullptr) {
        *outAlphaMult = 1.0f;
    }
    if (kind == OverheadMarkerKind::None || mode == QuestGuidanceMode::Off) {
        return false;
    }

    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer:
        if (!sensePulseActive) {
            return false;
        }
        if (kind == OverheadMarkerKind::TurnInGoldQuestion || kind == OverheadMarkerKind::TrackedTurnInGold) {
            return true;
        }
        if (kind == OverheadMarkerKind::TrackedTargetDiamond && isPrimaryQuest && questHintTier >= 3) {
            return true;
        }
        return false;

    case QuestGuidanceMode::ModernCrpg:
        if (kind == OverheadMarkerKind::TurnInGoldQuestion || kind == OverheadMarkerKind::TrackedTurnInGold) {
            if (outAlphaMult != nullptr) {
                *outAlphaMult = sensePulseActive ? 1.0f : 0.85f;
            }
            return true;
        }
        if (kind == OverheadMarkerKind::TrackedTargetDiamond && sensePulseActive) {
            return true;
        }
        return false;

    case QuestGuidanceMode::ClassicGuided:
        return true;

    case QuestGuidanceMode::Off:
        return false;
    }
    return false;
}

bool questShouldShowWorldPrimaryWaypoint(
    QuestGuidanceMode mode,
    RouteStatus routeStatus,
    int primaryHintTier,
    bool sensePulseActive,
    bool* outSoftDirectionalOnly)
{
    if (outSoftDirectionalOnly != nullptr) {
        *outSoftDirectionalOnly = false;
    }
    if (routeStatus == RouteStatus::None || routeStatus == RouteStatus::Unreachable || mode == QuestGuidanceMode::Off) {
        return false;
    }
    const bool isPortalOrExit = (routeStatus == RouteStatus::PortalHop || routeStatus == RouteStatus::WorldmapExit);

    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer:
        if (!sensePulseActive) {
            return false;
        }
        if (primaryHintTier < 2) {
            return false;
        }
        if (primaryHintTier == 2) {
            if (isPortalOrExit) {
                if (outSoftDirectionalOnly != nullptr) {
                    *outSoftDirectionalOnly = true;
                }
                return true;
            }
            return false;
        }
        return true;

    case QuestGuidanceMode::ModernCrpg:
        if (!sensePulseActive) {
            return false;
        }
        if (primaryHintTier >= 3) {
            return true;
        }
        if (isPortalOrExit) {
            if (outSoftDirectionalOnly != nullptr) {
                *outSoftDirectionalOnly = true;
            }
            return true;
        }
        return false;

    case QuestGuidanceMode::ClassicGuided:
        return true;

    case QuestGuidanceMode::Off:
        return false;
    }
    return false;
}

bool questShouldShowEdgeCompass(
    QuestGuidanceMode mode,
    int primaryHintTier,
    bool sensePulseActive)
{
    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer:
        return sensePulseActive && primaryHintTier >= 2;
    case QuestGuidanceMode::ModernCrpg:
        return sensePulseActive;
    case QuestGuidanceMode::ClassicGuided:
        return true;
    case QuestGuidanceMode::Off:
        return false;
    }
    return false;
}

bool questShouldShowElevatorHighlight(
    QuestGuidanceMode mode,
    int primaryHintTier)
{
    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer:
        return primaryHintTier >= 3;
    case QuestGuidanceMode::ModernCrpg:
    case QuestGuidanceMode::ClassicGuided:
        return true;
    case QuestGuidanceMode::Off:
        return false;
    }
    return false;
}

bool questShouldShowWorldmapTarget(
    QuestGuidanceMode mode,
    int primaryHintTier)
{
    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer:
        return primaryHintTier >= 2;
    case QuestGuidanceMode::ModernCrpg:
    case QuestGuidanceMode::ClassicGuided:
        return true;
    case QuestGuidanceMode::Off:
        return false;
    }
    return false;
}

QuestMapDisplayLevel questMapDisplayLevel(
    QuestGuidanceMode mode,
    int questHintTier)
{
    switch (mode) {
    case QuestGuidanceMode::ProgressiveExplorer:
        if (questHintTier >= 3) {
            return QuestMapDisplayLevel::Exact;
        }
        if (questHintTier == 2) {
            return QuestMapDisplayLevel::AreaCircle;
        }
        return QuestMapDisplayLevel::None;
    case QuestGuidanceMode::ModernCrpg:
        return (questHintTier >= 3) ? QuestMapDisplayLevel::Exact : QuestMapDisplayLevel::AreaCircle;
    case QuestGuidanceMode::ClassicGuided:
        return QuestMapDisplayLevel::Exact;
    case QuestGuidanceMode::Off:
        return QuestMapDisplayLevel::None;
    }
    return QuestMapDisplayLevel::None;
}

void QuestSensePulseState::trigger(uint32_t nowMs, uint32_t durationMs)
{
    if (durationMs == 0u) {
        cancel();
        return;
    }
    if (isActive(nowMs)) {
        // Smoothly extend active pulse without resetting startMs or stacking layers.
        endMs = nowMs + durationMs;
        return;
    }
    active = true;
    startMs = nowMs;
    endMs = nowMs + durationMs;
}

void QuestSensePulseState::cancel()
{
    active = false;
    startMs = 0u;
    endMs = 0u;
}

bool QuestSensePulseState::isActive(uint32_t nowMs) const
{
    return active && static_cast<int32_t>(endMs - nowMs) > 0;
}

float QuestSensePulseState::alpha(uint32_t nowMs, bool reduceMotion) const
{
    if (!isActive(nowMs)) {
        return 0.0f;
    }
    if (reduceMotion) {
        return 1.0f;
    }
    const uint32_t elapsed = static_cast<uint32_t>(nowMs - startMs);
    const uint32_t remaining = static_cast<uint32_t>(endMs - nowMs);
    const float fadeIn = (elapsed < kQuestSensePulseFadeInMs)
        ? (static_cast<float>(elapsed) / static_cast<float>(kQuestSensePulseFadeInMs))
        : 1.0f;
    const float fadeOut = (remaining < kQuestSensePulseFadeOutMs)
        ? (static_cast<float>(remaining) / static_cast<float>(kQuestSensePulseFadeOutMs))
        : 1.0f;
    return std::clamp(std::min(fadeIn, fadeOut), 0.0f, 1.0f);
}

QuestGuidanceProfile detectQuestGuidanceProfile(
    int globalVarsLength,
    int mapMaxCount,
    int scriptListLength,
    const char* arroyoVillageMapName,
    const char* klamathDowntownMapName,
    const char* denEntranceMapName,
    const char* script10FileName,
    const char* script76FileName)
{
    if (globalVarsLength < 790 || globalVarsLength > 820) {
        return QuestGuidanceProfile::Unsupported;
    }
    if (!equalsIgnoreCaseAscii(arroyoVillageMapName, "arvillag")
        || !equalsIgnoreCaseAscii(klamathDowntownMapName, "kladwtwn")
        || !equalsIgnoreCaseAscii(denEntranceMapName, "denbus1")) {
        return QuestGuidanceProfile::Unsupported;
    }
    if (!equalsIgnoreCaseAscii(script10FileName, "ahelder.int")
        || !equalsIgnoreCaseAscii(script76FileName, "kcardin.int")) {
        return QuestGuidanceProfile::Unsupported;
    }
    if (mapMaxCount >= 170 && scriptListLength >= 1500) {
        return QuestGuidanceProfile::Fo2Hf162dRpu;
    }
    if (mapMaxCount >= 150 && scriptListLength >= 1300) {
        return QuestGuidanceProfile::Fo2Vanilla;
    }
    return QuestGuidanceProfile::Unsupported;
}

int questHexTileDistance(int tileA, int tileB)
{
    if (tileA < 0 || tileA >= kHexGridSize || tileB < 0 || tileB >= kHexGridSize) {
        return kInvalidTileDistance;
    }
    if (tileA == tileB) {
        return 0;
    }
    // Fallout 2 odd-column staggered hex grid converted to cube coordinates.
    int colA = tileA % kHexGridWidth;
    int rowA = tileA / kHexGridWidth;
    int colB = tileB % kHexGridWidth;
    int rowB = tileB / kHexGridWidth;

    int xA = colA;
    int zA = rowA - ((colA + 1) >> 1);
    int yA = -xA - zA;

    int xB = colB;
    int zB = rowB - ((colB + 1) >> 1);
    int yB = -xB - zB;

    int dx = std::abs(xA - xB);
    int dy = std::abs(yA - yB);
    int dz = std::abs(zA - zB);
    return (dx + dy + dz) / 2;
}

// ============================================================================
// QuestEvalContext Accessors
// ============================================================================

int QuestEvalContext::getGvar(int idx) const
{
    return (callbacks != nullptr && callbacks->getGvar != nullptr)
        ? callbacks->getGvar(callbacks->userData, idx)
        : 0;
}

int QuestEvalContext::getMvar(int idx) const
{
    return (callbacks != nullptr && callbacks->getMvar != nullptr)
        ? callbacks->getMvar(callbacks->userData, idx)
        : 0;
}

int QuestEvalContext::getLvar(int objectId, int idx) const
{
    return (callbacks != nullptr && callbacks->getLvar != nullptr)
        ? callbacks->getLvar(callbacks->userData, objectId, idx)
        : 0;
}

int QuestEvalContext::getStat(int statIdx) const
{
    return (callbacks != nullptr && callbacks->getStat != nullptr)
        ? callbacks->getStat(callbacks->userData, statIdx)
        : 0;
}

int QuestEvalContext::getSkill(int skillIdx) const
{
    return (callbacks != nullptr && callbacks->getSkill != nullptr)
        ? callbacks->getSkill(callbacks->userData, skillIdx)
        : 0;
}

int QuestEvalContext::getItemCount(int pid) const
{
    return (callbacks != nullptr && callbacks->getItemCount != nullptr)
        ? callbacks->getItemCount(callbacks->userData, pid)
        : 0;
}

int QuestEvalContext::getPartyItemCount(int pid) const
{
    if (callbacks == nullptr) {
        return 0;
    }
    if (callbacks->getPartyItemCount != nullptr) {
        return callbacks->getPartyItemCount(callbacks->userData, pid);
    }
    if (callbacks->getItemCount != nullptr) {
        return callbacks->getItemCount(callbacks->userData, pid);
    }
    return 0;
}

int QuestEvalContext::getPerkRank(int perkIdx) const
{
    return (callbacks != nullptr && callbacks->getPerkRank != nullptr)
        ? callbacks->getPerkRank(callbacks->userData, perkIdx)
        : 0;
}

int QuestEvalContext::getLevel() const
{
    return (callbacks != nullptr && callbacks->getLevel != nullptr)
        ? callbacks->getLevel(callbacks->userData)
        : 0;
}

int QuestEvalContext::getKarma() const
{
    return (callbacks != nullptr && callbacks->getKarma != nullptr)
        ? callbacks->getKarma(callbacks->userData)
        : 0;
}

int QuestEvalContext::getTimeHour() const
{
    return (callbacks != nullptr && callbacks->getTimeHour != nullptr)
        ? callbacks->getTimeHour(callbacks->userData)
        : 0;
}

bool QuestEvalContext::isAreaKnown(int areaId) const
{
    return (callbacks != nullptr && callbacks->isAreaKnown != nullptr)
        ? callbacks->isAreaKnown(callbacks->userData, areaId)
        : false;
}

// ============================================================================
// Expression Compilation & Evaluation Entry Points
// ============================================================================

ExprRef compileExprIntoPool(
    const std::string& exprText,
    std::vector<ExprNode>* pool,
    std::string* errorOut)
{
    ExprParser parser(exprText, pool);
    return parser.parse(errorOut);
}

CompiledExpr compileConditionExpr(
    const std::string& exprText,
    std::string* errorOut)
{
    CompiledExpr out;
    out.ref = compileExprIntoPool(exprText, &out.nodes, errorOut);
    return out;
}

bool evalExprFromPool(
    const std::vector<ExprNode>& pool,
    ExprRef ref,
    const QuestEvalContext& ctx,
    bool defaultIfEmpty)
{
    if (ref.empty) {
        return defaultIfEmpty;
    }
    if (!ref.valid || ref.root < 0) {
        return false;
    }
    return evalNodeRec(pool, ref.root, ctx, 0);
}

bool evalConditionExpr(
    const CompiledExpr& expr,
    const QuestEvalContext& ctx,
    bool defaultIfEmpty)
{
    return evalExprFromPool(expr.nodes, expr.ref, ctx, defaultIfEmpty);
}

// ============================================================================
// RouteScratch & MapGraph
// ============================================================================

void RouteScratch::prepare(int nodeCount)
{
    if (nodeCount < 0) {
        nodeCount = 0;
    }
    const size_t n = static_cast<size_t>(nodeCount);
    if (dist.size() < n) {
        dist.resize(n, kInfCost);
        hops.resize(n, 0);
        parentNode.resize(n, -1);
        parentEdge.resize(n, -1);
        visitedStamp.resize(n, 0);
    }
    const size_t heapCap = std::max<size_t>(64, n * 4);
    if (heap.capacity() < heapCap) {
        heap.reserve(heapCap);
    }
}

void MapGraph::clear()
{
    maps_.clear();
    mapToCity_.clear();
    mapPresent_.clear();
    mapInGraph_.clear();
    mapRpuOnly_.clear();
    edges_.clear();
    nodeEdgeStart_.clear();
    exprPool_.clear();
    maxMapId_ = -1;
    nodeCount_ = 0;
}

int MapGraph::makeNodeId(int mapId, int elev) const
{
    if (mapId < 0 || mapId > maxMapId_ || elev < 0 || elev >= kQuestMaxElevations) {
        return -1;
    }
    return mapId * kQuestMaxElevations + elev;
}

bool MapGraph::hasDirectWorldmapExit(int mapId, int elev, QuestGuidanceProfile profile) const
{
    int nid = makeNodeId(mapId, elev);
    if (nid < 0 || nid >= nodeCount_) {
        return false;
    }
    const uint32_t eBegin = nodeEdgeStart_[static_cast<size_t>(nid)];
    const uint32_t eEnd = nodeEdgeStart_[static_cast<size_t>(nid + 1)];
    for (uint32_t ei = eBegin; ei < eEnd; ++ei) {
        const PortalEdge& e = edges_[ei];
        if (profile == QuestGuidanceProfile::Fo2Vanilla && e.rpuOnly) {
            continue;
        }
        if (e.toMap < 0 && e.kind == PortalEdgeKind::WorldmapExit) {
            return true;
        }
    }
    return false;
}

bool MapGraph::hasMap(int mapId) const
{
    return mapId >= 0 && static_cast<size_t>(mapId) < mapPresent_.size()
        && mapPresent_[static_cast<size_t>(mapId)] != 0;
}

int MapGraph::getCityForMap(int mapId) const
{
    if (mapId < 0 || static_cast<size_t>(mapId) >= mapToCity_.size()) {
        return -1;
    }
    return mapToCity_[static_cast<size_t>(mapId)];
}

bool MapGraph::isMapRpuOnly(int mapId) const
{
    if (mapId < 0 || static_cast<size_t>(mapId) >= mapRpuOnly_.size()) {
        return false;
    }
    return mapRpuOnly_[static_cast<size_t>(mapId)] != 0;
}

bool MapGraph::parse(const std::string& content, std::string* errorOut)
{
    clear();

    size_t pos = 0;
    int lineNo = 0;
    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        std::string rawLine = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? content.size() : nl + 1;
        ++lineNo;

        std::string line = stripCommentAndTrim(rawLine);
        if (line.empty()) {
            continue;
        }

        // Tokenize first tag
        size_t sp = 0;
        while (sp < line.size() && line[sp] != ' ' && line[sp] != '\t') {
            ++sp;
        }
        std::string tag = line.substr(0, sp);

        auto nextToken = [&](size_t& cursor, std::string* tok) -> bool {
            while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) {
                ++cursor;
            }
            if (cursor >= line.size()) {
                return false;
            }
            size_t start = cursor;
            while (cursor < line.size() && line[cursor] != ' ' && line[cursor] != '\t') {
                ++cursor;
            }
            *tok = line.substr(start, cursor - start);
            return true;
        };

        if (tag == "M") {
            std::string tMap, tCity, tRpu, extra;
            size_t cur = sp;
            if (!nextToken(cur, &tMap) || !nextToken(cur, &tCity) || !nextToken(cur, &tRpu) || nextToken(cur, &extra)) {
                if (errorOut != nullptr) {
                    *errorOut = "invalid M record at line " + std::to_string(lineNo);
                }
                clear();
                return false;
            }
            int32_t mapId = -1, cityId = -1;
            bool rpu = false;
            if (!parseSignedInt32Strict(tMap, &mapId) || mapId < 0 || mapId >= kMaxMapIdHardLimit
                || !parseSignedInt32Strict(tCity, &cityId)
                || !parseBoolFlagStrict(tRpu, &rpu)) {
                if (errorOut != nullptr) {
                    *errorOut = "invalid M field value at line " + std::to_string(lineNo);
                }
                clear();
                return false;
            }
            MapMeta meta;
            meta.mapId = mapId;
            meta.cityId = cityId;
            meta.rpuOnly = rpu;
            maps_.push_back(meta);
            if (mapId > maxMapId_) {
                maxMapId_ = mapId;
            }
        } else if (tag == "E") {
            // E <from_map> <from_elev> <to_map> <to_elev> <kind> <tile> <pid> <elev_id> <elev_lvl> <rpu_only> [cond_expr]
            std::string toks[10];
            size_t cur = sp;
            for (int i = 0; i < 10; ++i) {
                if (!nextToken(cur, &toks[i])) {
                    if (errorOut != nullptr) {
                        *errorOut = "truncated E record at line " + std::to_string(lineNo);
                    }
                    clear();
                    return false;
                }
            }
            int32_t vals[9] = {};
            for (int i = 0; i < 9; ++i) {
                if (!parseSignedInt32Strict(toks[i], &vals[i])) {
                    if (errorOut != nullptr) {
                        *errorOut = "invalid integer in E record at line " + std::to_string(lineNo);
                    }
                    clear();
                    return false;
                }
            }
            bool rpu = false;
            if (!parseBoolFlagStrict(toks[9], &rpu)) {
                if (errorOut != nullptr) {
                    *errorOut = "invalid rpu_only in E record at line " + std::to_string(lineNo);
                }
                clear();
                return false;
            }

            if (vals[0] < 0 || vals[0] >= kMaxMapIdHardLimit
                || vals[1] < 0 || vals[1] >= kQuestMaxElevations
                || vals[2] < -1 || vals[2] >= kMaxMapIdHardLimit
                || (vals[2] >= 0 && (vals[3] < 0 || vals[3] >= kQuestMaxElevations))
                || vals[4] < 0 || vals[4] > 6) {
                if (errorOut != nullptr) {
                    *errorOut = "out-of-range E record at line " + std::to_string(lineNo);
                }
                clear();
                return false;
            }

            PortalEdge edge;
            edge.fromMap = vals[0];
            edge.fromElev = vals[1];
            edge.toMap = vals[2];
            edge.toElev = (vals[2] < 0) ? 0 : vals[3];
            edge.kind = static_cast<PortalEdgeKind>(vals[4]);
            edge.tile = vals[5];
            edge.pid = vals[6];
            edge.elevatorId = vals[7];
            edge.elevatorLevel = vals[8];
            edge.rpuOnly = rpu;

            std::string condText = (cur < line.size()) ? trimCopy(line.substr(cur)) : std::string();
            if (!condText.empty()) {
                std::string exprErr;
                edge.condExpr = compileExprIntoPool(condText, &exprPool_, &exprErr);
                if (!edge.condExpr.isValid()) {
                    if (errorOut != nullptr) {
                        *errorOut = "invalid E cond_expr at line " + std::to_string(lineNo) + ": " + exprErr;
                    }
                    clear();
                    return false;
                }
            }

            if (edge.fromMap > maxMapId_) {
                maxMapId_ = edge.fromMap;
            }
            if (edge.toMap > maxMapId_) {
                maxMapId_ = edge.toMap;
            }
            edges_.push_back(edge);
        } else {
            if (errorOut != nullptr) {
                *errorOut = "unknown map_portals record tag '" + tag + "' at line " + std::to_string(lineNo);
            }
            clear();
            return false;
        }
    }

    finalizeIndex();
    return true;
}

void MapGraph::finalizeIndex()
{
    if (maxMapId_ < 0) {
        nodeCount_ = 0;
        return;
    }

    const size_t mapSlots = static_cast<size_t>(maxMapId_ + 1);
    mapToCity_.assign(mapSlots, -1);
    mapPresent_.assign(mapSlots, 0);
    mapInGraph_.assign(mapSlots, 0);
    mapRpuOnly_.assign(mapSlots, 0);

    for (const MapMeta& m : maps_) {
        if (m.mapId >= 0 && static_cast<size_t>(m.mapId) < mapSlots) {
            mapToCity_[static_cast<size_t>(m.mapId)] = m.cityId;
            mapPresent_[static_cast<size_t>(m.mapId)] = 1;
            mapInGraph_[static_cast<size_t>(m.mapId)] = 1;
            mapRpuOnly_[static_cast<size_t>(m.mapId)] = m.rpuOnly ? 1 : 0;
        }
    }
    for (const PortalEdge& e : edges_) {
        if (e.fromMap >= 0 && static_cast<size_t>(e.fromMap) < mapSlots) {
            mapInGraph_[static_cast<size_t>(e.fromMap)] = 1;
        }
        if (e.toMap >= 0 && static_cast<size_t>(e.toMap) < mapSlots) {
            mapInGraph_[static_cast<size_t>(e.toMap)] = 1;
        }
    }

    nodeCount_ = (maxMapId_ + 1) * kQuestMaxElevations;

    std::stable_sort(edges_.begin(), edges_.end(), [](const PortalEdge& a, const PortalEdge& b) {
        int na = a.fromMap * kQuestMaxElevations + a.fromElev;
        int nb = b.fromMap * kQuestMaxElevations + b.fromElev;
        return na < nb;
    });

    nodeEdgeStart_.assign(static_cast<size_t>(nodeCount_ + 1), 0);
    for (const PortalEdge& e : edges_) {
        int nid = e.fromMap * kQuestMaxElevations + e.fromElev;
        if (nid >= 0 && nid < nodeCount_) {
            ++nodeEdgeStart_[static_cast<size_t>(nid + 1)];
        }
    }
    for (int i = 1; i <= nodeCount_; ++i) {
        nodeEdgeStart_[static_cast<size_t>(i)] += nodeEdgeStart_[static_cast<size_t>(i - 1)];
    }
}

std::vector<MapGraphNode> MapGraph::collectActiveNodes(QuestGuidanceProfile profile) const
{
    std::vector<MapGraphNode> nodes;
    if (profile == QuestGuidanceProfile::Unsupported || nodeCount_ <= 0) {
        return nodes;
    }

    std::vector<uint8_t> seen(static_cast<size_t>(nodeCount_), 0);
    auto mark = [&](int mapId, int elev) {
        if (mapId < 0 || mapId > maxMapId_ || elev < 0 || elev >= kQuestMaxElevations) {
            return;
        }
        if (profile == QuestGuidanceProfile::Fo2Vanilla) {
            if (mapId >= kQuestVanillaMaxMapCount || isMapRpuOnly(mapId)) {
                return;
            }
        }
        int nid = mapId * kQuestMaxElevations + elev;
        seen[static_cast<size_t>(nid)] = 1;
    };

    for (const PortalEdge& e : edges_) {
        if (profile == QuestGuidanceProfile::Fo2Vanilla && e.rpuOnly) {
            continue;
        }
        mark(e.fromMap, e.fromElev);
        if (e.toMap >= 0) {
            mark(e.toMap, e.toElev);
        }
    }

    for (int nid = 0; nid < nodeCount_; ++nid) {
        if (seen[static_cast<size_t>(nid)] != 0) {
            MapGraphNode n;
            n.mapId = nid / kQuestMaxElevations;
            n.elev = nid % kQuestMaxElevations;
            nodes.push_back(n);
        }
    }
    return nodes;
}

RouteResult MapGraph::findRoute(
    const RouteRequest& req,
    const QuestEvalContext& ctx,
    RouteScratch* scratch) const
{
    RouteResult out;
    if (req.profile == QuestGuidanceProfile::Unsupported) {
        out.status = RouteStatus::None;
        return out;
    }

    if (req.fromMap < 0 || req.fromElev < 0 || req.fromElev >= kQuestMaxElevations
        || req.targetMap < 0 || req.targetElev < 0 || req.targetElev >= kQuestMaxElevations) {
        out.status = RouteStatus::Unreachable;
        return out;
    }

    if (req.profile == QuestGuidanceProfile::Fo2Vanilla) {
        if (req.fromMap >= kQuestVanillaMaxMapCount || req.targetMap >= kQuestVanillaMaxMapCount
            || isMapRpuOnly(req.fromMap) || isMapRpuOnly(req.targetMap)) {
            out.status = RouteStatus::Unreachable;
            return out;
        }
    }

    int resolvedTargetCity = req.targetCity >= 0 ? req.targetCity : getCityForMap(req.targetMap);
    int resolvedFromCity = getCityForMap(req.fromMap);

    // Case 1: Same map & same elevation -> direct target / multi-target / radius zone.
    if (req.fromMap == req.targetMap && req.fromElev == req.targetElev) {
        if (req.targetMode == QuestStageMode::MultiTarget) {
            out.status = RouteStatus::MultiTarget;
        } else if (req.targetMode == QuestStageMode::Radius) {
            out.status = RouteStatus::RadiusZone;
            out.targetRadius = req.targetRadius;
            if (req.fromTile >= 0 && req.targetTile >= 0 && req.targetRadius > 0) {
                out.inRadiusZone = (questHexTileDistance(req.fromTile, req.targetTile) <= req.targetRadius);
            }
        } else {
            out.status = RouteStatus::DirectTarget;
        }
        out.targetTile = req.targetTile;
        out.hopCount = 0;
        out.portalBlocked = false;
        out.hasFirstEdge = false;
        return out;
    }

    if (nodeCount_ <= 0 || scratch == nullptr) {
        out.status = RouteStatus::Unreachable;
        return out;
    }

    int startNode = makeNodeId(req.fromMap, req.fromElev);
    int goalNode = makeNodeId(req.targetMap, req.targetElev);
    if (startNode < 0 || startNode >= nodeCount_) {
        out.status = RouteStatus::Unreachable;
        return out;
    }

    // Ensure targetMap is actually registered in the graph (via M or E) for worldmap fallback.
    bool targetKnownInGraph = (req.targetMap >= 0
        && static_cast<size_t>(req.targetMap) < mapInGraph_.size()
        && mapInGraph_[static_cast<size_t>(req.targetMap)] != 0);

    scratch->prepare(nodeCount_);
    ++scratch->currentStamp;
    if (scratch->currentStamp == 0) {
        std::fill(scratch->visitedStamp.begin(), scratch->visitedStamp.end(), 0u);
        scratch->currentStamp = 1;
    }
    const uint32_t stamp = scratch->currentStamp;

    scratch->visitedStamp[static_cast<size_t>(startNode)] = stamp;
    scratch->dist[static_cast<size_t>(startNode)] = 0;
    scratch->hops[static_cast<size_t>(startNode)] = 0;
    scratch->parentNode[static_cast<size_t>(startNode)] = -1;
    scratch->parentEdge[static_cast<size_t>(startNode)] = -1;

    scratch->heap.clear();
    RouteHeapGreater cmp;
    scratch->heap.push_back({ 0, 0, startNode });
    std::push_heap(scratch->heap.begin(), scratch->heap.end(), cmp);

    int32_t bestWmCost = kInfCost;
    int32_t bestWmHops = kInfCost;
    int32_t bestWmFromNode = -1;
    int32_t bestWmEdgeIdx = -1;

    while (!scratch->heap.empty()) {
        std::pop_heap(scratch->heap.begin(), scratch->heap.end(), cmp);
        RouteScratch::HeapItem cur = scratch->heap.back();
        scratch->heap.pop_back();

        const size_t uIdx = static_cast<size_t>(cur.node);
        if (scratch->visitedStamp[uIdx] != stamp || cur.cost > scratch->dist[uIdx]
            || (cur.cost == scratch->dist[uIdx] && cur.hops > scratch->hops[uIdx])) {
            continue;
        }

        // If we already settled goalNode and bestWmCost is <= cur.cost, we can stop early
        // when goalNode was reached or unreachable; keeping the check simple:
        const uint32_t eBegin = nodeEdgeStart_[uIdx];
        const uint32_t eEnd = nodeEdgeStart_[uIdx + 1];
        for (uint32_t ei = eBegin; ei < eEnd; ++ei) {
            const PortalEdge& e = edges_[ei];
            if (req.profile == QuestGuidanceProfile::Fo2Vanilla) {
                if (e.rpuOnly || e.fromMap >= kQuestVanillaMaxMapCount
                    || (e.toMap >= 0 && (e.toMap >= kQuestVanillaMaxMapCount || isMapRpuOnly(e.toMap)))) {
                    continue;
                }
            }

            bool unlocked = evalExprFromPool(exprPool_, e.condExpr, ctx, true);
            int32_t edgeWeight = unlocked ? 1 : (1 + kQuestBlockedEdgePenalty);
            int32_t nextCost = cur.cost + edgeWeight;
            int32_t nextHops = cur.hops + 1;

            if (e.toMap < 0) {
                // Worldmap exit or escape script portal to worldmap.
                if (nextCost < bestWmCost || (nextCost == bestWmCost && nextHops < bestWmHops)) {
                    bestWmCost = nextCost;
                    bestWmHops = nextHops;
                    bestWmFromNode = cur.node;
                    bestWmEdgeIdx = static_cast<int32_t>(ei);
                }
                continue;
            }

            int v = makeNodeId(e.toMap, e.toElev);
            if (v < 0 || v >= nodeCount_) {
                continue;
            }
            const size_t vIdx = static_cast<size_t>(v);
            bool unseen = (scratch->visitedStamp[vIdx] != stamp);
            if (unseen || nextCost < scratch->dist[vIdx]
                || (nextCost == scratch->dist[vIdx] && nextHops < scratch->hops[vIdx])) {
                scratch->visitedStamp[vIdx] = stamp;
                scratch->dist[vIdx] = nextCost;
                scratch->hops[vIdx] = nextHops;
                scratch->parentNode[vIdx] = cur.node;
                scratch->parentEdge[vIdx] = static_cast<int32_t>(ei);
                scratch->heap.push_back({ nextCost, nextHops, v });
                std::push_heap(scratch->heap.begin(), scratch->heap.end(), cmp);
            }
        }
    }

    bool hasDirect = (goalNode >= 0 && goalNode < nodeCount_
        && scratch->visitedStamp[static_cast<size_t>(goalNode)] == stamp);
    int32_t directCost = hasDirect ? scratch->dist[static_cast<size_t>(goalNode)] : kInfCost;
    int32_t directHops = hasDirect ? scratch->hops[static_cast<size_t>(goalNode)] : 0;

    bool hasWm = (bestWmEdgeIdx >= 0 && bestWmCost < kInfCost);

    auto reconstructFirstEdge = [&](int32_t endNode, int32_t terminalEdgeIdx) -> int32_t {
        if (endNode == startNode) {
            return terminalEdgeIdx;
        }
        int32_t curNode = endNode;
        int32_t firstEdge = -1;
        int guard = 0;
        while (curNode != startNode && curNode >= 0 && curNode < nodeCount_ && guard <= nodeCount_) {
            int32_t prev = scratch->parentNode[static_cast<size_t>(curNode)];
            int32_t pedge = scratch->parentEdge[static_cast<size_t>(curNode)];
            if (prev < 0 || pedge < 0) {
                return -1;
            }
            if (prev == startNode) {
                firstEdge = pedge;
                break;
            }
            curNode = prev;
            ++guard;
        }
        return firstEdge;
    };

    auto fillFirstEdge = [&](int32_t edgeIdx) {
        if (edgeIdx < 0 || static_cast<size_t>(edgeIdx) >= edges_.size()) {
            return;
        }
        const PortalEdge& e = edges_[static_cast<size_t>(edgeIdx)];
        out.hasFirstEdge = true;
        out.firstEdge.kind = e.kind;
        out.firstEdge.tile = e.tile;
        out.firstEdge.pid = e.pid;
        out.firstEdge.elevatorId = e.elevatorId;
        out.firstEdge.elevatorLevel = e.elevatorLevel;
        out.firstEdge.nextMap = e.toMap;
        out.firstEdge.nextElev = e.toElev;
    };

    // Decision: prefer direct interior route when unlocked, OR when locked inside same map/city.
    bool sameCity = (req.fromMap == req.targetMap)
        || (resolvedFromCity >= 0 && resolvedTargetCity >= 0 && resolvedFromCity == resolvedTargetCity);
    bool useDirect = false;
    if (hasDirect) {
        if (directCost < kQuestBlockedEdgePenalty) {
            useDirect = true;
        } else if (sameCity || !hasWm || bestWmCost >= kQuestBlockedEdgePenalty) {
            useDirect = true;
        }
    }

    if (useDirect) {
        int32_t firstIdx = reconstructFirstEdge(goalNode, -1);
        if (firstIdx < 0) {
            out.status = RouteStatus::Unreachable;
            return out;
        }
        out.status = RouteStatus::PortalHop;
        out.hopCount = directHops;
        out.portalBlocked = (directCost >= kQuestBlockedEdgePenalty);
        fillFirstEdge(firstIdx);
        return out;
    }

    // No interior path: same-map different-elevation with no interior stairs/elevator
    // is unreachable unless both elevations are independent surface variants with direct WorldmapExits.
    if (req.fromMap == req.targetMap) {
        if (!(hasDirectWorldmapExit(req.fromMap, req.fromElev, req.profile)
                && hasDirectWorldmapExit(req.targetMap, req.targetElev, req.profile))) {
            out.status = RouteStatus::Unreachable;
            return out;
        }
    }

    // Cross-map / cross-city fallback via nearest WorldmapExit or escape ScriptPortal.
    if (hasWm && targetKnownInGraph && (resolvedTargetCity >= 0 || hasMap(req.targetMap))) {
        int32_t firstIdx = reconstructFirstEdge(bestWmFromNode, bestWmEdgeIdx);
        if (firstIdx < 0) {
            out.status = RouteStatus::Unreachable;
            return out;
        }
        out.status = RouteStatus::WorldmapExit;
        out.hopCount = bestWmHops;
        out.portalBlocked = (bestWmCost >= kQuestBlockedEdgePenalty);
        fillFirstEdge(firstIdx);
        out.worldmapTarget.valid = (resolvedTargetCity >= 0);
        out.worldmapTarget.targetCity = resolvedTargetCity;
        out.worldmapTarget.cityKnown = (resolvedTargetCity >= 0) && ctx.isAreaKnown(resolvedTargetCity);
        out.worldmapTarget.locationMsgId = req.targetLocationMsgId;
        return out;
    }

    out.status = RouteStatus::Unreachable;
    return out;
}

int MapGraph::getRecommendedElevatorLevel(const RouteResult& route, int elevatorId)
{
    if (elevatorId < 0 || !route.hasFirstEdge) {
        return -1;
    }
    if (route.firstEdge.kind != PortalEdgeKind::Elevator) {
        return -1;
    }
    if (route.firstEdge.elevatorId != elevatorId) {
        return -1;
    }
    if (route.firstEdge.elevatorLevel < 0 || route.firstEdge.elevatorLevel >= kQuestMaxElevatorLevels) {
        return -1;
    }
    return route.firstEdge.elevatorLevel;
}

// ============================================================================
// QuestGuidanceDb Parser (SPEC.md §4.3)
// ============================================================================

void QuestGuidanceDb::clear()
{
    quests_.clear();
    exprPool_.clear();
}

int QuestGuidanceDb::findQuestIndexById(const std::string& id) const
{
    for (size_t i = 0; i < quests_.size(); ++i) {
        if (quests_[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int QuestGuidanceDb::findQuestIndexByTrackerFields(
    int locationMsgId,
    int gvar,
    int displayVal,
    int completedVal) const
{
    for (size_t i = 0; i < quests_.size(); ++i) {
        const QuestDef& q = quests_[i];
        if (q.locationMsgId == locationMsgId && q.gvar == gvar
            && q.displayVal == displayVal && q.completedVal == completedVal) {
            return static_cast<int>(i);
        }
    }
    // Fallback if thresholds slightly differ in a mod: match unique (location, gvar, displayVal) or (location, gvar).
    int fallbackIdx = -1;
    int matchCount = 0;
    for (size_t i = 0; i < quests_.size(); ++i) {
        const QuestDef& q = quests_[i];
        if (q.locationMsgId == locationMsgId && q.gvar == gvar) {
            if (q.displayVal == displayVal) {
                return static_cast<int>(i);
            }
            fallbackIdx = static_cast<int>(i);
            ++matchCount;
        }
    }
    return (matchCount == 1) ? fallbackIdx : -1;
}

bool QuestGuidanceDb::sliceSingleQuest(size_t index, QuestGuidanceDb* out) const
{
    if (out == nullptr || index >= quests_.size()) {
        return false;
    }
    out->quests_.clear();
    out->quests_.push_back(quests_[index]);
    out->exprPool_ = exprPool_;
    return true;
}

bool QuestGuidanceDb::parse(const std::string& content, std::string* errorOut)
{
    clear();

    QuestDef* curQuest = nullptr;
    bool inHeaderSection = false;
    size_t pos = 0;
    int lineNo = 0;

    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        std::string rawLine = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? content.size() : nl + 1;
        ++lineNo;

        std::string line = stripCommentAndTrim(rawLine);
        if (line.empty()) {
            continue;
        }

        if (line.front() == '[' && line.back() == ']') {
            std::string sec = trimCopy(line.substr(1, line.size() - 2));
            if (sec.empty()) {
                if (errorOut != nullptr) {
                    *errorOut = "empty section header at line " + std::to_string(lineNo);
                }
                clear();
                return false;
            }
            if (toLowerAscii(sec) == "header") {
                curQuest = nullptr;
                inHeaderSection = true;
                continue;
            }
            inHeaderSection = false;
            QuestDef q;
            q.id = sec;
            quests_.push_back(std::move(q));
            curQuest = &quests_.back();
            continue;
        }

        if (inHeaderSection) {
            continue;
        }
        if (curQuest == nullptr) {
            if (errorOut != nullptr) {
                *errorOut = "key-value outside section at line " + std::to_string(lineNo);
            }
            clear();
            return false;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            if (errorOut != nullptr) {
                *errorOut = "missing '=' at line " + std::to_string(lineNo);
            }
            clear();
            return false;
        }

        std::string key = toLowerAscii(trimCopy(line.substr(0, eq)));
        std::string val = trimCopy(line.substr(eq + 1));

        auto parseIntField = [&](int* target) -> bool {
            int32_t v = 0;
            if (!parseSignedInt32Strict(val, &v)) {
                if (errorOut != nullptr) {
                    *errorOut = "invalid integer for '" + key + "' at line " + std::to_string(lineNo);
                }
                return false;
            }
            *target = v;
            return true;
        };

        auto parseExprField = [&](ExprRef* target) -> bool {
            std::string exprErr;
            *target = compileExprIntoPool(val, &exprPool_, &exprErr);
            if (!target->isValid()) {
                if (errorOut != nullptr) {
                    *errorOut = "invalid expression for '" + key + "' at line " + std::to_string(lineNo) + ": " + exprErr;
                }
                return false;
            }
            return true;
        };

        bool ok = true;
        int stageNum = 0;
        std::string stageField;
        if (parseStageKeyPrefix(key, &stageNum, &stageField)) {
            QuestStageDef* st = findOrAddStage(curQuest, stageNum);
            if (stageField == "cond") ok = parseExprField(&st->cond);
            else if (stageField == "mode") {
                if (!parseQuestStageMode(val, &st->mode)) {
                    if (errorOut != nullptr) {
                        *errorOut = "invalid stage mode '" + val + "' at line " + std::to_string(lineNo);
                    }
                    ok = false;
                }
            } else if (stageField == "city") ok = parseIntField(&st->city);
            else if (stageField == "map") ok = parseIntField(&st->map);
            else if (stageField == "elev") ok = parseIntField(&st->elev);
            else if (stageField == "script") ok = parseIntField(&st->script);
            else if (stageField == "pid") ok = parseIntField(&st->pid);
            else if (stageField == "tile") ok = parseIntField(&st->tile);
            else if (stageField == "radius") ok = parseIntField(&st->radius);
            else if (stageField == "turnin_map") ok = parseIntField(&st->turninMap);
            else if (stageField == "turnin_elev") ok = parseIntField(&st->turninElev);
            else if (stageField == "turnin_script") ok = parseIntField(&st->turninScript);
            else if (stageField == "turnin_pid") ok = parseIntField(&st->turninPid);
            else if (stageField == "turnin_tile") ok = parseIntField(&st->turninTile);
            else if (stageField == "ready_to_turnin") {
                if (!parseBoolFlagStrict(val, &st->readyToTurnIn)) {
                    if (errorOut != nullptr) {
                        *errorOut = "invalid bool for '" + key + "' at line " + std::to_string(lineNo);
                    }
                    ok = false;
                } else {
                    st->hasExplicitReadyToTurnIn = true;
                }
            } else if (stageField == "turnin_cond") ok = parseExprField(&st->turninCond);
            // Unknown stage subkeys are ignored gracefully for forward compatibility.
        } else if (key == "location_msg") ok = parseIntField(&curQuest->locationMsgId);
        else if (key == "gvar") ok = parseIntField(&curQuest->gvar);
        else if (key == "display_val") ok = parseIntField(&curQuest->displayVal);
        else if (key == "completed_val") ok = parseIntField(&curQuest->completedVal);
        else if (key == "rpu_only" || key == "requires_rpu") {
            if (!parseBoolFlagStrict(val, &curQuest->rpuOnly)) {
                if (errorOut != nullptr) {
                    *errorOut = "invalid bool for '" + key + "' at line " + std::to_string(lineNo);
                }
                ok = false;
            }
        } else if (key == "town_enemy_gvar") ok = parseIntField(&curQuest->townEnemyGvar);
        else if (key == "hostile_lvar") ok = parseIntField(&curQuest->hostileLvar);
        else if (key == "completed_cond") ok = parseExprField(&curQuest->completedCond);
        else if (key == "failed_cond" || key == "fail_cond") ok = parseExprField(&curQuest->failedCond);
        else if (key == "active_cond") ok = parseExprField(&curQuest->activeCond);
        else if (key == "giver_map") ok = parseIntField(&curQuest->giverMap);
        else if (key == "giver_elev") ok = parseIntField(&curQuest->giverElev);
        else if (key == "giver_script") ok = parseIntField(&curQuest->giverScript);
        else if (key == "giver_pid") ok = parseIntField(&curQuest->giverPid);
        else if (key == "giver_tile") ok = parseIntField(&curQuest->giverTile);
        else if (key == "giver_cond") ok = parseExprField(&curQuest->giverCond);
        // Unknown keys ignored gracefully for forward compatibility.

        if (!ok) {
            clear();
            return false;
        }
    }

    // Sort stages ascending by stageNumber inside each quest.
    for (QuestDef& q : quests_) {
        std::sort(q.stages.begin(), q.stages.end(), [](const QuestStageDef& a, const QuestStageDef& b) {
            return a.stageNumber < b.stageNumber;
        });
    }
    return true;
}

// ============================================================================
// QuestGuidanceEvaluator (5-State Machine + Single-NPC Aggregator)
// ============================================================================

bool EvaluatorBufferCapacities::operator==(const EvaluatorBufferCapacities& rhs) const
{
    return npcMarkersCap == rhs.npcMarkersCap
        && questStatesCap == rhs.questStatesCap
        && scratchNpcBestCap == rhs.scratchNpcBestCap
        && scratchNpcQuestCap == rhs.scratchNpcQuestCap
        && routeDistCap == rhs.routeDistCap
        && routeHopsCap == rhs.routeHopsCap
        && routeParentNodeCap == rhs.routeParentNodeCap
        && routeParentEdgeCap == rhs.routeParentEdgeCap
        && routeStampCap == rhs.routeStampCap
        && routeHeapCap == rhs.routeHeapCap;
}

void QuestGuidanceEvaluator::prepare(const MapGraph& graph, const QuestGuidanceDb& db, size_t maxNpcCapacity)
{
    routeScratch_.prepare(graph.nodeCount());
    const size_t qCount = db.questCount();
    if (questStates_.capacity() < qCount) {
        questStates_.reserve(qCount);
    }
    if (npcMarkers_.capacity() < maxNpcCapacity) {
        npcMarkers_.reserve(maxNpcCapacity);
    }
    if (scratchNpcBest_.capacity() < maxNpcCapacity) {
        scratchNpcBest_.reserve(maxNpcCapacity);
    }
    if (scratchNpcQuest_.capacity() < maxNpcCapacity) {
        scratchNpcQuest_.reserve(maxNpcCapacity);
    }
}

EvaluatorBufferCapacities QuestGuidanceEvaluator::getBufferCapacities() const
{
    EvaluatorBufferCapacities caps;
    caps.npcMarkersCap = npcMarkers_.capacity();
    caps.questStatesCap = questStates_.capacity();
    caps.scratchNpcBestCap = scratchNpcBest_.capacity();
    caps.scratchNpcQuestCap = scratchNpcQuest_.capacity();
    caps.routeDistCap = routeScratch_.dist.capacity();
    caps.routeHopsCap = routeScratch_.hops.capacity();
    caps.routeParentNodeCap = routeScratch_.parentNode.capacity();
    caps.routeParentEdgeCap = routeScratch_.parentEdge.capacity();
    caps.routeStampCap = routeScratch_.visitedStamp.capacity();
    caps.routeHeapCap = routeScratch_.heap.capacity();
    return caps;
}

bool QuestGuidanceEvaluator::isVanillaAnchorAllowed(int mapId, int scriptIndex) const
{
    if (mapId >= kQuestVanillaMaxMapCount) {
        return false;
    }
    if (scriptIndex >= kQuestVanillaMaxScriptCount) {
        return false;
    }
    return true;
}

int QuestGuidanceEvaluator::findBestMatchingNpc(
    const MapNpcSnapshot* npcs,
    size_t npcCount,
    int curMap,
    int anchorMap,
    int anchorElev,
    int anchorScript,
    int anchorPid,
    int anchorTile) const
{
    if (npcs == nullptr || npcCount == 0 || anchorMap < 0 || anchorScript < 0 || curMap != anchorMap) {
        return -1;
    }
    int bestIdx = -1;
    int bestDist = kInvalidTileDistance + 1;
    for (size_t i = 0; i < npcCount; ++i) {
        const MapNpcSnapshot& npc = npcs[i];
        if (npc.elevation != anchorElev || npc.scriptIndex != anchorScript) {
            continue;
        }
        if (anchorPid >= 0 && npc.pid != anchorPid) {
            continue;
        }
        int dist = (anchorTile >= 0 && npc.tile >= 0) ? questHexTileDistance(npc.tile, anchorTile) : 0;
        if (bestIdx < 0 || dist < bestDist) {
            bestIdx = static_cast<int>(i);
            bestDist = dist;
        }
    }
    return bestIdx;
}

void QuestGuidanceEvaluator::evaluateCached(
    const MapGraph& graph,
    const QuestGuidanceDb& db,
    const QuestEvalContext& ctx,
    const QuestEvalOptions& options,
    const PrimaryQuestSelector& primary,
    const MapNpcSnapshot* npcs,
    size_t npcCount)
{
    npcMarkers_.clear();
    questStates_.clear();
    primaryState_ = PrimaryGuidanceState {};
    evaluatedRpuOnlyCount_ = 0;
    vanillaOobCount_ = 0;

    if (options.profile == QuestGuidanceProfile::Unsupported) {
        enabled_ = false;
        return;
    }
    enabled_ = true;

    const auto& quests = db.quests();
    const auto& pool = db.exprPool();
    questStates_.resize(quests.size());

    scratchNpcBest_.assign(npcCount, OverheadMarkerKind::None);
    scratchNpcQuest_.assign(npcCount, -1);

    auto applyNpcMarker = [&](size_t npcIdx, OverheadMarkerKind cand, int questIdx) {
        if (npcIdx >= npcCount || cand == OverheadMarkerKind::None) {
            return;
        }
        if (ctx.inCombat) {
            return;
        }
        const MapNpcSnapshot& npc = npcs[npcIdx];
        if (!npc.alive || npc.hostile) {
            return;
        }
        if (overheadMarkerPriority(cand) > overheadMarkerPriority(scratchNpcBest_[npcIdx])) {
            scratchNpcBest_[npcIdx] = cand;
            scratchNpcQuest_[npcIdx] = questIdx;
        }
    };

    auto filterMarkerByOptions = [&](OverheadMarkerKind raw) -> OverheadMarkerKind {
        if (ctx.inCombat) {
            return OverheadMarkerKind::None;
        }
        switch (raw) {
        case OverheadMarkerKind::None:
            return OverheadMarkerKind::None;
        case OverheadMarkerKind::InProgressSilverQuestion:
            return (options.overheadMarkersMode >= 2) ? raw : OverheadMarkerKind::None;
        case OverheadMarkerKind::AvailableAmberExclaim:
            return (options.overheadMarkersMode >= 1) ? raw : OverheadMarkerKind::None;
        case OverheadMarkerKind::TurnInGoldQuestion:
            return (options.overheadMarkersMode >= 1) ? raw : OverheadMarkerKind::None;
        case OverheadMarkerKind::TrackedTargetDiamond:
            return options.compassTrackerEnabled ? raw : OverheadMarkerKind::None;
        case OverheadMarkerKind::TrackedTurnInGold:
            if (options.overheadMarkersMode >= 1 && options.compassTrackerEnabled) {
                return OverheadMarkerKind::TrackedTurnInGold;
            }
            if (options.overheadMarkersMode >= 1) {
                return OverheadMarkerKind::TurnInGoldQuestion;
            }
            if (options.compassTrackerEnabled) {
                return OverheadMarkerKind::TrackedTargetDiamond;
            }
            return OverheadMarkerKind::None;
        }
        return OverheadMarkerKind::None;
    };

    // Pass 1: Evaluate lifecycle state for every quest and locate primary active quest.
    int primaryCandidateQuestIdx = -1;
    int primaryCandidateStageIdx = -1;

    for (size_t qi = 0; qi < quests.size(); ++qi) {
        const QuestDef& q = quests[qi];
        QuestEvalResult& qr = questStates_[qi];
        qr = QuestEvalResult {};
        qr.questIndex = static_cast<int>(qi);

        if (options.profile == QuestGuidanceProfile::Fo2Vanilla && q.rpuOnly) {
            qr.filteredByProfile = true;
            qr.state = QuestLifecycleState::Hidden;
            continue;
        }
        if (q.rpuOnly) {
            ++evaluatedRpuOnlyCount_;
        }

        const bool townSuppressed = (q.townEnemyGvar >= 0 && ctx.getGvar(q.townEnemyGvar) != 0);
        qr.townSuppressed = townSuppressed;

        // State 1: Completed (INV-3: terminal, zero markers/route)
        bool isCompleted = false;
        if (!q.completedCond.isEmpty()) {
            isCompleted = evalExprFromPool(pool, q.completedCond, ctx, false);
        } else if (q.gvar >= 0) {
            isCompleted = (ctx.getGvar(q.gvar) >= q.completedVal);
        }
        if (isCompleted) {
            qr.state = QuestLifecycleState::Completed;
            continue;
        }

        // State 2: Failed (INV-3: terminal, zero markers/route)
        if (!q.failedCond.isEmpty() && evalExprFromPool(pool, q.failedCond, ctx, false)) {
            qr.state = QuestLifecycleState::Failed;
            continue;
        }

        // State 3: Active-Stage
        bool isActive = false;
        if (!q.activeCond.isEmpty()) {
            isActive = evalExprFromPool(pool, q.activeCond, ctx, false);
        } else if (q.gvar >= 0) {
            isActive = (ctx.getGvar(q.gvar) >= q.displayVal);
        }

        if (isActive) {
            // Match highest true stage first.
            int matchedStage = -1;
            for (int si = static_cast<int>(q.stages.size()) - 1; si >= 0; --si) {
                const QuestStageDef& st = q.stages[static_cast<size_t>(si)];
                if (options.profile == QuestGuidanceProfile::Fo2Vanilla) {
                    if (!isVanillaAnchorAllowed(st.map, st.script)
                        || (st.map >= 0 && graph.isMapRpuOnly(st.map))) {
                        continue;
                    }
                }
                if (evalExprFromPool(pool, st.cond, ctx, true)) {
                    matchedStage = si;
                    break;
                }
            }

            if (matchedStage >= 0) {
                const QuestStageDef& st = q.stages[static_cast<size_t>(matchedStage)];
                qr.state = QuestLifecycleState::ActiveStage;
                qr.activeStageIndex = matchedStage;

                bool ready = st.readyToTurnIn;
                if (!st.turninCond.isEmpty()) {
                    bool turninMet = evalExprFromPool(pool, st.turninCond, ctx, false);
                    ready = st.hasExplicitReadyToTurnIn ? (st.readyToTurnIn && turninMet) : turninMet;
                }
                qr.readyToTurnIn = ready;

                if (questMatchesPrimarySelector(q, primary) && primaryCandidateQuestIdx < 0) {
                    primaryCandidateQuestIdx = static_cast<int>(qi);
                    primaryCandidateStageIdx = matchedStage;
                }
            } else {
                qr.state = QuestLifecycleState::Hidden;
            }
            continue;
        }

        // State 4: Available (conservative rule: omitted giver_cond => Hidden)
        if (!q.giverCond.isEmpty()) {
            if (options.profile == QuestGuidanceProfile::Fo2Vanilla) {
                if (!isVanillaAnchorAllowed(q.giverMap, q.giverScript)
                    || (q.giverMap >= 0 && graph.isMapRpuOnly(q.giverMap))) {
                    qr.filteredByProfile = true;
                    qr.state = QuestLifecycleState::Hidden;
                    continue;
                }
            }

            QuestEvalContext giverCtx = ctx;
            int giverNpcIdx = findBestMatchingNpc(
                npcs, npcCount, ctx.currentMap,
                q.giverMap, q.giverElev, q.giverScript, q.giverPid, q.giverTile);
            if (giverNpcIdx >= 0) {
                giverCtx.subjectObjectId = npcs[giverNpcIdx].objectId;
                giverCtx.subjectAlive = npcs[giverNpcIdx].alive;
            }
            bool giverHostile = false;
            if (giverNpcIdx >= 0) {
                const MapNpcSnapshot& gNpc = npcs[giverNpcIdx];
                if (!gNpc.alive || gNpc.hostile) {
                    giverHostile = true;
                } else if (q.hostileLvar >= 0 && ctx.getLvar(gNpc.objectId, q.hostileLvar) != 0) {
                    giverHostile = true;
                }
            }
            if (!townSuppressed && !giverHostile && evalExprFromPool(pool, q.giverCond, giverCtx, false)) {
                qr.state = QuestLifecycleState::Available;
            } else {
                qr.state = QuestLifecycleState::Hidden;
            }
        } else {
            qr.state = QuestLifecycleState::Hidden;
        }
    }

    // Pass 2: Emit NPC overhead markers with strict single-NPC priority arbitration.
    for (size_t qi = 0; qi < quests.size(); ++qi) {
        const QuestDef& q = quests[qi];
        const QuestEvalResult& qr = questStates_[qi];
        if (qr.filteredByProfile || qr.townSuppressed || ctx.inCombat) {
            continue;
        }

        const bool isPrimary = (static_cast<int>(qi) == primaryCandidateQuestIdx);

        if (qr.state == QuestLifecycleState::Available) {
            if (ctx.currentMap == q.giverMap && ctx.currentElev == q.giverElev) {
                int npcIdx = findBestMatchingNpc(
                    npcs, npcCount, ctx.currentMap,
                    q.giverMap, q.giverElev, q.giverScript, q.giverPid, q.giverTile);
                if (npcIdx >= 0) {
                    const MapNpcSnapshot& npc = npcs[npcIdx];
                    bool lvarHostile = (q.hostileLvar >= 0 && ctx.getLvar(npc.objectId, q.hostileLvar) != 0);
                    if (!lvarHostile && npc.alive && !npc.hostile) {
                        if (options.profile == QuestGuidanceProfile::Fo2Vanilla
                            && !isVanillaAnchorAllowed(q.giverMap, npc.scriptIndex)) {
                            ++vanillaOobCount_;
                        } else {
                            OverheadMarkerKind mk = filterMarkerByOptions(OverheadMarkerKind::AvailableAmberExclaim);
                            applyNpcMarker(static_cast<size_t>(npcIdx), mk, static_cast<int>(qi));
                        }
                    }
                }
            }
        } else if (qr.state == QuestLifecycleState::ActiveStage && qr.activeStageIndex >= 0) {
            const QuestStageDef& st = q.stages[static_cast<size_t>(qr.activeStageIndex)];

            // 2a. Turn-in NPC marker (gold ? / tracked gold ? / silver ?).
            int tMap = -1;
            int tElev = 0;
            int tScript = -1;
            int tPid = -1;
            int tTile = -1;
            bool hasTurninAnchor = false;
            if (st.turninMap >= 0 || st.turninScript >= 0) {
                tMap = (st.turninMap >= 0) ? st.turninMap : st.map;
                tElev = st.turninElev;
                tScript = st.turninScript;
                tPid = st.turninPid;
                tTile = st.turninTile;
                hasTurninAnchor = true;
            } else if (qr.readyToTurnIn || !st.turninCond.isEmpty()) {
                tMap = st.map;
                tElev = st.elev;
                tScript = st.script;
                tPid = st.pid;
                tTile = st.tile;
                hasTurninAnchor = true;
            }

            if (hasTurninAnchor && ctx.currentMap == tMap && ctx.currentElev == tElev) {
                bool allowed = true;
                if (options.profile == QuestGuidanceProfile::Fo2Vanilla
                    && (!isVanillaAnchorAllowed(tMap, tScript) || (tMap >= 0 && graph.isMapRpuOnly(tMap)))) {
                    allowed = false;
                }
                if (allowed) {
                    int npcIdx = findBestMatchingNpc(npcs, npcCount, ctx.currentMap, tMap, tElev, tScript, tPid, tTile);
                    if (npcIdx >= 0) {
                        const MapNpcSnapshot& npc = npcs[npcIdx];
                        bool lvarHostile = (q.hostileLvar >= 0 && ctx.getLvar(npc.objectId, q.hostileLvar) != 0);
                        if (!lvarHostile && npc.alive && !npc.hostile) {
                            OverheadMarkerKind rawKind = OverheadMarkerKind::None;
                            if (qr.readyToTurnIn) {
                                rawKind = isPrimary
                                    ? OverheadMarkerKind::TrackedTurnInGold
                                    : OverheadMarkerKind::TurnInGoldQuestion;
                            } else {
                                rawKind = OverheadMarkerKind::InProgressSilverQuestion;
                            }
                            applyNpcMarker(static_cast<size_t>(npcIdx), filterMarkerByOptions(rawKind), static_cast<int>(qi));
                        }
                    }
                }
            }

            // 2b. Primary tracked stage target marker (TrackedTargetDiamond) for Exact & MultiTarget.
            // Note: Radius mode intentionally does NOT pin individual NPCs (anti-spoiler).
            if (isPrimary && options.compassTrackerEnabled && st.mode != QuestStageMode::Radius
                && ctx.currentMap == st.map && ctx.currentElev == st.elev && st.script >= 0) {
                if (st.mode == QuestStageMode::MultiTarget) {
                    for (size_t ni = 0; ni < npcCount; ++ni) {
                        const MapNpcSnapshot& npc = npcs[ni];
                        if (npc.elevation != st.elev || npc.scriptIndex != st.script) {
                            continue;
                        }
                        if (st.pid >= 0 && npc.pid != st.pid) {
                            continue;
                        }
                        if (!npc.alive || npc.hostile) {
                            continue;
                        }
                        bool lvarHostile = (q.hostileLvar >= 0 && ctx.getLvar(npc.objectId, q.hostileLvar) != 0);
                        if (lvarHostile) {
                            continue;
                        }
                        applyNpcMarker(ni, filterMarkerByOptions(OverheadMarkerKind::TrackedTargetDiamond), static_cast<int>(qi));
                    }
                } else if (!qr.readyToTurnIn) {
                    // Do not overwrite an in-progress turn-in NPC's silver '?' when the
                    // stage target anchor is the same turn-in NPC waiting on turnin_cond.
                    bool sameAsPendingTurnin = hasTurninAnchor && (tMap == st.map)
                        && (tElev == st.elev) && (tScript == st.script);
                    if (!sameAsPendingTurnin) {
                        int npcIdx = findBestMatchingNpc(
                            npcs, npcCount, ctx.currentMap, st.map, st.elev, st.script, st.pid, st.tile);
                        if (npcIdx >= 0) {
                            const MapNpcSnapshot& npc = npcs[npcIdx];
                            bool lvarHostile = (q.hostileLvar >= 0 && ctx.getLvar(npc.objectId, q.hostileLvar) != 0);
                            if (!lvarHostile && npc.alive && !npc.hostile) {
                                applyNpcMarker(static_cast<size_t>(npcIdx),
                                    filterMarkerByOptions(OverheadMarkerKind::TrackedTargetDiamond),
                                    static_cast<int>(qi));
                            }
                        }
                    }
                }
            }
        }
    }

    // Materialize non-None markers into pre-allocated npcMarkers_.
    for (size_t ni = 0; ni < npcCount; ++ni) {
        if (scratchNpcBest_[ni] != OverheadMarkerKind::None) {
            const MapNpcSnapshot& npc = npcs[ni];
            if (options.profile == QuestGuidanceProfile::Fo2Vanilla
                && (ctx.currentMap >= kQuestVanillaMaxMapCount || npc.scriptIndex >= kQuestVanillaMaxScriptCount)) {
                ++vanillaOobCount_;
                continue;
            }
            NpcOverheadMarker m;
            m.objectId = npc.objectId;
            m.scriptIndex = npc.scriptIndex;
            m.pid = npc.pid;
            m.tile = npc.tile;
            m.elevation = npc.elevation;
            m.kind = scratchNpcBest_[ni];
            m.questIndex = scratchNpcQuest_[ni];
            npcMarkers_.push_back(m);
        }
    }

    // Pass 3: Compute primary quest route (suppressed in combat or when compass tracker is off).
    if (!ctx.inCombat && options.compassTrackerEnabled
        && primaryCandidateQuestIdx >= 0 && primaryCandidateStageIdx >= 0) {
        const QuestDef& pq = quests[static_cast<size_t>(primaryCandidateQuestIdx)];
        const QuestEvalResult& pqr = questStates_[static_cast<size_t>(primaryCandidateQuestIdx)];
        const QuestStageDef& pst = pq.stages[static_cast<size_t>(primaryCandidateStageIdx)];

        if (!pqr.townSuppressed) {
            int targetMap = pst.map;
            int targetElev = pst.elev;
            int targetTile = pst.tile;
            int targetScript = pst.script;
            int targetPid = pst.pid;
            int targetCity = pst.city;
            QuestStageMode routeMode = pst.mode;

            // If readyToTurnIn and an explicit turn-in anchor is provided, route to the turn-in NPC.
            if (pqr.readyToTurnIn && (pst.turninMap >= 0 || pst.turninScript >= 0)) {
                if (pst.turninMap >= 0) {
                    targetMap = pst.turninMap;
                    targetElev = pst.turninElev;
                    targetCity = graph.getCityForMap(targetMap);
                }
                if (pst.turninTile >= 0) {
                    targetTile = pst.turninTile;
                }
                targetScript = pst.turninScript;
                targetPid = pst.turninPid;
                routeMode = QuestStageMode::Exact;
            }

            primaryState_.valid = true;
            primaryState_.questIndex = primaryCandidateQuestIdx;
            primaryState_.stageIndex = primaryCandidateStageIdx;
            primaryState_.mode = routeMode;
            primaryState_.readyToTurnIn = pqr.readyToTurnIn;

            // Bind live target NPC tile / remaining count on current map when applicable.
            if (ctx.currentMap == targetMap && ctx.currentElev == targetElev && routeMode != QuestStageMode::Radius && targetScript >= 0) {
                if (routeMode == QuestStageMode::MultiTarget) {
                    int remaining = 0;
                    int bestObjId = -1;
                    int bestTile = targetTile;
                    int bestDist = kInvalidTileDistance + 1;
                    for (size_t ni = 0; ni < npcCount; ++ni) {
                        const MapNpcSnapshot& npc = npcs[ni];
                        if (!npc.alive || npc.elevation != targetElev || npc.scriptIndex != targetScript) {
                            continue;
                        }
                        if (targetPid >= 0 && npc.pid != targetPid) {
                            continue;
                        }
                        ++remaining;
                        int refTile = (ctx.currentTile >= 0) ? ctx.currentTile : targetTile;
                        int d = (refTile >= 0 && npc.tile >= 0) ? questHexTileDistance(refTile, npc.tile) : 0;
                        if (bestObjId < 0 || d < bestDist) {
                            bestObjId = npc.objectId;
                            bestTile = npc.tile;
                            bestDist = d;
                        }
                    }
                    primaryState_.remainingTargets = remaining;
                    primaryState_.boundTargetObjectId = bestObjId;
                    if (bestTile >= 0) {
                        targetTile = bestTile;
                    }
                } else {
                    int npcIdx = findBestMatchingNpc(
                        npcs, npcCount, ctx.currentMap, targetMap, targetElev, targetScript, targetPid, targetTile);
                    if (npcIdx >= 0 && npcs[npcIdx].alive) {
                        primaryState_.boundTargetObjectId = npcs[npcIdx].objectId;
                        if (npcs[npcIdx].tile >= 0) {
                            targetTile = npcs[npcIdx].tile;
                        }
                    }
                }
            }

            RouteRequest rreq;
            rreq.fromMap = ctx.currentMap;
            rreq.fromElev = ctx.currentElev;
            rreq.fromTile = ctx.currentTile;
            rreq.targetMap = targetMap;
            rreq.targetElev = targetElev;
            rreq.targetCity = targetCity;
            rreq.targetLocationMsgId = pq.locationMsgId;
            rreq.targetMode = routeMode;
            rreq.targetTile = targetTile;
            rreq.targetRadius = pst.radius;
            rreq.profile = options.profile;

            primaryState_.route = graph.findRoute(rreq, ctx, &routeScratch_);

            if (options.profile == QuestGuidanceProfile::Fo2Vanilla) {
                if (primaryState_.route.hasFirstEdge && primaryState_.route.firstEdge.nextMap >= kQuestVanillaMaxMapCount) {
                    ++vanillaOobCount_;
                }
            }
        }
    }
}

OverheadMarkerKind QuestGuidanceEvaluator::markerForObjectId(int objectId) const
{
    for (const NpcOverheadMarker& m : npcMarkers_) {
        if (m.objectId == objectId) {
            return m.kind;
        }
    }
    return OverheadMarkerKind::None;
}

WorldmapGuidanceTarget QuestGuidanceEvaluator::worldmapTarget() const
{
    if (!enabled_ || !primaryState_.valid) {
        return WorldmapGuidanceTarget {};
    }
    return primaryState_.route.worldmapTarget;
}

int QuestGuidanceEvaluator::recommendedElevatorLevel(int elevatorId) const
{
    if (!enabled_ || !primaryState_.valid) {
        return -1;
    }
    return MapGraph::getRecommendedElevatorLevel(primaryState_.route, elevatorId);
}

// ============================================================================
// Per-Quest Progressive Hint Text Database (`quest_hints_{en,chs,cht}.ini`)
// ============================================================================

void QuestHintsDb::clear()
{
    entries_.clear();
}

bool QuestHintsDb::parse(const std::string& content, std::string* errorOut)
{
    clear();

    QuestHintsEntry* curEntry = nullptr;
    bool inHeaderSection = false;
    size_t pos = 0;
    int lineNo = 0;

    // Strip UTF-8 BOM if present at start of file.
    if (content.size() >= 3
        && static_cast<unsigned char>(content[0]) == 0xEF
        && static_cast<unsigned char>(content[1]) == 0xBB
        && static_cast<unsigned char>(content[2]) == 0xBF) {
        pos = 3;
    }

    auto findOrAddHintsStage = [](QuestHintsEntry* entry, int stageNum) -> QuestStageHints* {
        for (QuestStageHints& st : entry->stages) {
            if (st.stageNumber == stageNum) {
                return &st;
            }
        }
        QuestStageHints st;
        st.stageNumber = stageNum;
        entry->stages.push_back(std::move(st));
        return &entry->stages.back();
    };

    auto unescapeValue = [](const std::string& raw) -> std::string {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == 'n') {
                out.push_back('\n');
                ++i;
            } else {
                out.push_back(raw[i]);
            }
        }
        return out;
    };

    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        std::string rawLine = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? content.size() : nl + 1;
        ++lineNo;

        std::string line = trimCopy(rawLine);
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }

        if (line.front() == '[' && line.back() == ']') {
            std::string sec = trimCopy(line.substr(1, line.size() - 2));
            if (sec.empty()) {
                if (errorOut != nullptr) {
                    *errorOut = "empty section header at line " + std::to_string(lineNo);
                }
                clear();
                return false;
            }
            if (toLowerAscii(sec) == "header") {
                curEntry = nullptr;
                inHeaderSection = true;
                continue;
            }
            inHeaderSection = false;
            curEntry = nullptr;
            for (QuestHintsEntry& existing : entries_) {
                if (existing.questId == sec) {
                    curEntry = &existing;
                    break;
                }
            }
            if (curEntry == nullptr) {
                QuestHintsEntry entry;
                entry.questId = sec;
                entries_.push_back(std::move(entry));
                curEntry = &entries_.back();
            }
            continue;
        }

        if (inHeaderSection) {
            continue;
        }
        if (curEntry == nullptr) {
            if (errorOut != nullptr) {
                *errorOut = "key-value outside section at line " + std::to_string(lineNo);
            }
            clear();
            return false;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            if (errorOut != nullptr) {
                *errorOut = "missing '=' at line " + std::to_string(lineNo);
            }
            clear();
            return false;
        }

        std::string key = toLowerAscii(trimCopy(line.substr(0, eq)));
        std::string val = unescapeValue(trimCopy(line.substr(eq + 1)));

        int stageNum = 0;
        std::string field;
        if (parseStageKeyPrefix(key, &stageNum, &field)) {
            QuestStageHints* st = findOrAddHintsStage(curEntry, stageNum);
            if (field == "l1") {
                st->l1 = std::move(val);
            } else if (field == "l3") {
                st->l3 = std::move(val);
            } else if (field == "l1_vanilla") {
                st->l1Vanilla = std::move(val);
            } else if (field == "l3_vanilla") {
                st->l3Vanilla = std::move(val);
            }
        }
    }

    for (QuestHintsEntry& entry : entries_) {
        std::sort(entry.stages.begin(), entry.stages.end(), [](const QuestStageHints& a, const QuestStageHints& b) {
            return a.stageNumber < b.stageNumber;
        });
    }
    return true;
}

const QuestStageHints* QuestHintsDb::findStage(const std::string& questId, int stageNumber) const
{
    if (questId.empty() || stageNumber <= 0) {
        return nullptr;
    }
    for (const QuestHintsEntry& entry : entries_) {
        if (entry.questId != questId) {
            continue;
        }
        for (const QuestStageHints& st : entry.stages) {
            if (st.stageNumber == stageNumber) {
                return &st;
            }
        }
        return nullptr;
    }
    return nullptr;
}

const std::string* QuestHintsDb::getStageL1Hint(
    const std::string& questId,
    int stageNumber,
    QuestGuidanceProfile profile) const
{
    const QuestStageHints* st = findStage(questId, stageNumber);
    if (st == nullptr) {
        return nullptr;
    }
    if (profile == QuestGuidanceProfile::Fo2Vanilla && !st->l1Vanilla.empty()) {
        return &st->l1Vanilla;
    }
    return st->l1.empty() ? nullptr : &st->l1;
}

const std::string* QuestHintsDb::getStageL3Hint(
    const std::string& questId,
    int stageNumber,
    QuestGuidanceProfile profile) const
{
    const QuestStageHints* st = findStage(questId, stageNumber);
    if (st == nullptr) {
        return nullptr;
    }
    if (profile == QuestGuidanceProfile::Fo2Vanilla && !st->l3Vanilla.empty()) {
        return &st->l3Vanilla;
    }
    return st->l3.empty() ? nullptr : &st->l3;
}

bool QuestHintsDb::hasStageL1Hint(
    const std::string& questId,
    int stageNumber,
    QuestGuidanceProfile profile) const
{
    return getStageL1Hint(questId, stageNumber, profile) != nullptr;
}

bool QuestHintsDb::hasStageL3Hint(
    const std::string& questId,
    int stageNumber,
    QuestGuidanceProfile profile) const
{
    return getStageL3Hint(questId, stageNumber, profile) != nullptr;
}

// ============================================================================
// Per-Quest Progressive Tier State Machine & Revisit-NPC Deepening
// ============================================================================

void QuestProgressiveManager::reset()
{
    entries_.clear();
    cancelDialogSession();
}

void QuestProgressiveManager::cancelDialogSession()
{
    sessionDepth_ = 0;
    dialogInBarter_ = false;
    sessionSpeaker_ = DialogSpeakerInfo {};
    sessionPreActiveStages_.clear();
}

void QuestProgressiveManager::syncActiveStages(
    const std::vector<ActiveQuestStageSnapshot>& activeQuests,
    int currentMapId,
    uint32_t currentGameTicks)
{
    std::unordered_set<std::string> stillActive;
    stillActive.reserve(activeQuests.size() + 4);

    for (const ActiveQuestStageSnapshot& snap : activeQuests) {
        if (snap.questKey.empty() || snap.stageIndex <= 0) {
            continue;
        }
        stillActive.insert(snap.questKey);
        auto it = entries_.find(snap.questKey);
        if (it == entries_.end()) {
            QuestProgressEntry entry;
            entry.stageIndex = snap.stageIndex;
            entry.hintTier = 0;
            entry.visitedOtherMap = false;
            entry.stageStartMapId = currentMapId;
            entry.stageStartGameTicks = currentGameTicks;
            entry.accumRealSec = 0u;
            entry.accumRealMsRem = 0u;
            entries_.emplace(snap.questKey, entry);
        } else if (it->second.stageIndex != snap.stageIndex) {
            // Stage Advance Auto-Reset: return to L0 free exploration for the new stage.
            it->second.stageIndex = snap.stageIndex;
            it->second.hintTier = 0;
            it->second.visitedOtherMap = false;
            it->second.stageStartMapId = currentMapId;
            it->second.stageStartGameTicks = currentGameTicks;
            it->second.accumRealSec = 0u;
            it->second.accumRealMsRem = 0u;
        } else if (currentMapId >= 0) {
            if (it->second.stageStartMapId < 0) {
                it->second.stageStartMapId = currentMapId;
            } else if (currentMapId != it->second.stageStartMapId) {
                it->second.visitedOtherMap = true;
            }
        }
    }

    // Prune entries for quests that are no longer ActiveStage (Completed/Failed/Hidden/Available).
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (stillActive.find(it->first) == stillActive.end()) {
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
}

void QuestProgressiveManager::onMapObserved(int currentMapId)
{
    if (currentMapId < 0) {
        return;
    }
    for (auto& kv : entries_) {
        QuestProgressEntry& entry = kv.second;
        if (entry.stageStartMapId < 0) {
            entry.stageStartMapId = currentMapId;
        } else if (currentMapId != entry.stageStartMapId) {
            entry.visitedOtherMap = true;
        }
    }
}

void QuestProgressiveManager::advanceRealTimeMs(uint32_t deltaMs)
{
    if (deltaMs == 0u || entries_.empty()) {
        return;
    }
    // Clamp a single frame delta so OS sleep/suspend cannot jump 10 minutes at once.
    const uint32_t clampedMs = std::min(deltaMs, 5000u);
    for (auto& kv : entries_) {
        QuestProgressEntry& entry = kv.second;
        uint32_t totalMs = entry.accumRealMsRem + clampedMs;
        uint32_t addSec = totalMs / 1000u;
        entry.accumRealMsRem = totalMs % 1000u;
        if (addSec > 0u) {
            if (entry.accumRealSec <= std::numeric_limits<uint32_t>::max() - addSec) {
                entry.accumRealSec += addSec;
            } else {
                entry.accumRealSec = std::numeric_limits<uint32_t>::max();
            }
        }
    }
}

int QuestProgressiveManager::getHintTier(const std::string& questKey) const
{
    auto it = entries_.find(questKey);
    if (it == entries_.end()) {
        return 0;
    }
    return std::clamp(it->second.hintTier, kQuestHintTierMin, kQuestHintTierMax);
}

const QuestProgressEntry* QuestProgressiveManager::getEntry(const std::string& questKey) const
{
    auto it = entries_.find(questKey);
    return (it != entries_.end()) ? &it->second : nullptr;
}

int QuestProgressiveManager::stepHintTier(
    const std::string& questKey,
    int currentStageIndex,
    int currentMapId,
    uint32_t currentGameTicks)
{
    if (questKey.empty() || currentStageIndex <= 0) {
        return 0;
    }
    auto it = entries_.find(questKey);
    if (it == entries_.end()) {
        QuestProgressEntry entry;
        entry.stageIndex = currentStageIndex;
        entry.hintTier = 1;
        entry.visitedOtherMap = false;
        entry.stageStartMapId = currentMapId;
        entry.stageStartGameTicks = currentGameTicks;
        entry.accumRealSec = 0u;
        entry.accumRealMsRem = 0u;
        entries_.emplace(questKey, entry);
        return 1;
    }
    if (it->second.stageIndex != currentStageIndex) {
        it->second.stageIndex = currentStageIndex;
        it->second.hintTier = 1;
        it->second.visitedOtherMap = false;
        it->second.stageStartMapId = currentMapId;
        it->second.stageStartGameTicks = currentGameTicks;
        it->second.accumRealSec = 0u;
        it->second.accumRealMsRem = 0u;
        return 1;
    }
    if (it->second.hintTier < kQuestHintTierMax) {
        ++it->second.hintTier;
    }
    return it->second.hintTier;
}

bool QuestProgressiveManager::resetHintTier(const std::string& questKey)
{
    auto it = entries_.find(questKey);
    if (it == entries_.end() || it->second.hintTier == 0) {
        return false;
    }
    it->second.hintTier = 0;
    return true;
}

bool QuestProgressiveManager::isEntryRevisitMature(
    const QuestProgressEntry& entry,
    uint32_t currentGameTicks)
{
    if (entry.visitedOtherMap) {
        return true;
    }
    if (entry.accumRealSec >= kQuestRevisitMaturityRealSec) {
        return true;
    }
    if (currentGameTicks >= entry.stageStartGameTicks
        && (currentGameTicks - entry.stageStartGameTicks) >= kQuestRevisitMaturityGameTicks) {
        return true;
    }
    return false;
}

void QuestProgressiveManager::beginDialogSession(
    const DialogSpeakerInfo& speaker,
    const std::vector<ActiveQuestStageSnapshot>& activeBefore)
{
    if (sessionDepth_ == 0) {
        dialogInBarter_ = false;
        sessionSpeaker_ = speaker;
        sessionPreActiveStages_.clear();
        sessionPreActiveStages_.reserve(activeBefore.size() + 4);
        for (const ActiveQuestStageSnapshot& snap : activeBefore) {
            if (!snap.questKey.empty() && snap.stageIndex > 0) {
                sessionPreActiveStages_[snap.questKey] = snap.stageIndex;
            }
        }
    }
    ++sessionDepth_;
}

void QuestProgressiveManager::setDialogInBarter(bool inBarter)
{
    dialogInBarter_ = inBarter;
}

bool QuestProgressiveManager::speakerMatchesQuestForRevisit(
    const QuestDef& q,
    int activeStageIdxInVec,
    const QuestEvalResult& qr,
    const DialogSpeakerInfo& speaker)
{
    if (speaker.scriptIndex < 0) {
        return false;
    }
    auto matchesAnchor = [&](int anchorScript, int anchorPid) -> bool {
        if (anchorScript < 0 || speaker.scriptIndex != anchorScript) {
            return false;
        }
        if (anchorPid >= 0 && speaker.pid != anchorPid) {
            return false;
        }
        return true;
    };

    if (matchesAnchor(q.giverScript, q.giverPid)) {
        return true;
    }

    if (activeStageIdxInVec >= 0 && static_cast<size_t>(activeStageIdxInVec) < q.stages.size()) {
        const QuestStageDef& st = q.stages[static_cast<size_t>(activeStageIdxInVec)];
        if (st.turninScript >= 0) {
            if (matchesAnchor(st.turninScript, st.turninPid)) {
                return true;
            }
        } else if (qr.readyToTurnIn || !st.turninCond.isEmpty()) {
            if (matchesAnchor(st.script, st.pid)) {
                return true;
            }
        }
    }
    return false;
}

RevisitDialogResult QuestProgressiveManager::endDialogSession(
    QuestGuidanceMode mode,
    QuestGuidanceProfile profile,
    bool inCombat,
    const DialogSpeakerInfo& speakerAfter,
    const QuestGuidanceDb& db,
    const QuestHintsDb& hintsDb,
    const std::vector<QuestEvalResult>& questStatesAfter,
    uint32_t currentGameTicks,
    const QuestEvalContext* evalCtx)
{
    RevisitDialogResult out;
    if (sessionDepth_ <= 0) {
        return out;
    }
    if (dialogInBarter_) {
        // Still inside a barter sub-loop: never end or trigger revisit.
        return out;
    }
    --sessionDepth_;
    if (sessionDepth_ > 0) {
        // Nested re-entry: wait until the outermost dialog session ends.
        return out;
    }

    DialogSpeakerInfo speaker = speakerAfter;
    if (speaker.name.empty()) {
        speaker.name = sessionSpeaker_.name;
    }
    if (speaker.scriptIndex < 0) {
        speaker.scriptIndex = sessionSpeaker_.scriptIndex;
    }
    if (speaker.pid < 0) {
        speaker.pid = sessionSpeaker_.pid;
    }
    if (speaker.objectId == -1) {
        speaker.objectId = sessionSpeaker_.objectId;
    }

    std::unordered_map<std::string, int> preStages = std::move(sessionPreActiveStages_);
    sessionPreActiveStages_.clear();
    sessionSpeaker_ = DialogSpeakerInfo {};

    // Gate 1: Mode must be Progressive Explorer (0) or Modern CRPG (1), profile valid.
    if ((mode != QuestGuidanceMode::ProgressiveExplorer && mode != QuestGuidanceMode::ModernCrpg)
        || profile == QuestGuidanceProfile::Unsupported) {
        return out;
    }

    // Gate 2: Not in combat, speaker alive and non-hostile.
    if (inCombat || !speaker.alive || speaker.hostile || speaker.scriptIndex < 0) {
        return out;
    }

    const auto& quests = db.quests();
    for (const QuestEvalResult& qr : questStatesAfter) {
        if (qr.questIndex < 0 || static_cast<size_t>(qr.questIndex) >= quests.size()) {
            continue;
        }
        if (qr.filteredByProfile || qr.townSuppressed || qr.state != QuestLifecycleState::ActiveStage || qr.activeStageIndex < 0) {
            continue;
        }
        const QuestDef& q = quests[static_cast<size_t>(qr.questIndex)];
        if (profile == QuestGuidanceProfile::Fo2Vanilla && q.rpuOnly) {
            continue;
        }
        if (static_cast<size_t>(qr.activeStageIndex) >= q.stages.size()) {
            continue;
        }
        if (q.hostileLvar >= 0 && evalCtx != nullptr && speaker.objectId != -1
            && evalCtx->getLvar(speaker.objectId, q.hostileLvar) != 0) {
            continue;
        }

        // Gate 3: Speaker matches giver OR current stage turnin.
        if (!speakerMatchesQuestForRevisit(q, qr.activeStageIndex, qr, speaker)) {
            continue;
        }

        const int stageNum = q.stages[static_cast<size_t>(qr.activeStageIndex)].stageNumber;

        // Gate 4: Quest was ALREADY at exact same (questKey, stageIndex) before dialog
        // and is STILL at that exact same (questKey, stageIndex) after dialog.
        auto preIt = preStages.find(q.id);
        if (preIt == preStages.end() || preIt->second != stageNum) {
            continue;
        }

        auto entryIt = entries_.find(q.id);
        if (entryIt == entries_.end() || entryIt->second.stageIndex != stageNum) {
            continue;
        }

        // Gate 5: hintTier == 0 and L1 hint text exists for this profile.
        if (entryIt->second.hintTier != 0) {
            continue;
        }
        if (!hintsDb.hasStageL1Hint(q.id, stageNum, profile)) {
            continue;
        }

        // Gate 6: Maturity threshold (visitedOtherMap OR >= 10 min real-time OR >= 6h game time).
        if (!isEntryRevisitMature(entryIt->second, currentGameTicks)) {
            continue;
        }

        entryIt->second.hintTier = 1;
        ++out.upgradedCount;
        out.upgradedQuestKeys.push_back(q.id);
    }

    if (out.upgradedCount > 0) {
        out.speakerName = speaker.name;
    }
    return out;
}

std::string QuestProgressiveManager::serializeMetaSection() const
{
    std::ostringstream out;
    out << "[quest_guidance]\n";
    out << "version=1\n";

    std::vector<std::string> keys;
    keys.reserve(entries_.size());
    for (const auto& kv : entries_) {
        if (!kv.first.empty() && kv.second.stageIndex > 0) {
            keys.push_back(kv.first);
        }
    }
    std::sort(keys.begin(), keys.end());

    for (const std::string& k : keys) {
        const QuestProgressEntry& e = entries_.at(k);
        out << k << "="
            << e.stageIndex << ","
            << std::clamp(e.hintTier, kQuestHintTierMin, kQuestHintTierMax) << ","
            << (e.visitedOtherMap ? 1 : 0) << ","
            << e.stageStartGameTicks << ","
            << e.accumRealSec << "\n";
    }
    return out.str();
}

bool QuestProgressiveManager::deserializeMetaSection(const std::string& iniText)
{
    entries_.clear();
    if (iniText.empty()) {
        return false;
    }

    bool inSection = false;
    bool sawSection = false;
    bool versionOk = true;
    size_t pos = 0;

    while (pos < iniText.size()) {
        size_t nl = iniText.find('\n', pos);
        std::string rawLine = (nl == std::string::npos) ? iniText.substr(pos) : iniText.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? iniText.size() : nl + 1;

        std::string line = trimCopy(rawLine);
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            std::string sec = toLowerAscii(trimCopy(line.substr(1, line.size() - 2)));
            if (sec == "quest_guidance") {
                inSection = true;
                sawSection = true;
            } else if (inSection) {
                break;
            } else {
                inSection = false;
            }
            continue;
        }
        if (!inSection) {
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = trimCopy(line.substr(0, eq));
        std::string val = trimCopy(line.substr(eq + 1));
        if (key.empty()) {
            continue;
        }
        if (toLowerAscii(key) == "version") {
            int32_t ver = 0;
            if (!parseSignedInt32Strict(val, &ver) || ver != 1) {
                versionOk = false;
                break;
            }
            continue;
        }

        // Parse 4 or 5 CSV fields: stageIndex,hintTier,explored,stageStartGameTicks[,accumRealSec]
        std::vector<std::string> parts;
        size_t p = 0;
        while (p <= val.size()) {
            size_t comma = val.find(',', p);
            if (comma == std::string::npos) {
                parts.push_back(trimCopy(val.substr(p)));
                break;
            }
            parts.push_back(trimCopy(val.substr(p, comma - p)));
            p = comma + 1;
        }
        if (parts.size() < 4 || parts.size() > 5) {
            continue;
        }

        int32_t stageIdx = 0;
        int32_t tier = 0;
        int32_t explored = 0;
        uint32_t startTicks = 0;
        uint32_t realSec = 0;
        if (!parseSignedInt32Strict(parts[0], &stageIdx) || stageIdx <= 0
            || !parseSignedInt32Strict(parts[1], &tier)
            || !parseSignedInt32Strict(parts[2], &explored)
            || !parseUint32Strict(parts[3], &startTicks)) {
            continue;
        }
        if (parts.size() == 5 && !parseUint32Strict(parts[4], &realSec)) {
            continue;
        }

        QuestProgressEntry entry;
        entry.stageIndex = stageIdx;
        entry.hintTier = std::clamp(static_cast<int>(tier), kQuestHintTierMin, kQuestHintTierMax);
        entry.visitedOtherMap = (explored != 0);
        entry.stageStartMapId = -1;
        entry.stageStartGameTicks = startTicks;
        entry.accumRealSec = realSec;
        entry.accumRealMsRem = 0u;
        entries_[key] = entry;
    }

    if (!sawSection || !versionOk) {
        entries_.clear();
        return false;
    }
    return true;
}

} // namespace fallout
