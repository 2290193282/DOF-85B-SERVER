#ifndef OLDSRV_CN_LUCKY_UPGRADE_POLICY_H_
#define OLDSRV_CN_LUCKY_UPGRADE_POLICY_H_

#include <string>

namespace cn_lucky_upgrade {

struct Row {
    Row() : present(false), down(0), stay(0), up(0) {}
    bool present;
    int down, stay, up;
};

struct Table {
    Table() : ready(false) {}
    bool ready;
    Row rows[3][32];
};

// Minimal token grammar deliberately rejects floats, includes, duplicate
// kinds/levels, incomplete blocks and unbounded rows. No global lexer state
// is touched by the gameplay resolver.
enum TokenKind { END, INTEGER, TAG, STRING, INVALID };
struct Token {
    Token() : kind(INVALID), value(0) {}
    TokenKind kind;
    int value;
    std::string text;
};

template <typename Next>
bool Parse(Next next, Table* output) {
    if (!output) return false;
    Table result;
    bool kinds[3] = {false, false, false};
    unsigned tokens = 0;
    Token token;
    for (int blocks = 0; blocks < 4; ++blocks) {
        if (++tokens > 512 || !next(token)) return false;
        if (token.kind == END) {
            if (!kinds[0] || !kinds[1]) return false;
            result.ready = true;
            *output = result;
            return true;
        }
        if (blocks == 3 || token.kind != TAG ||
            token.text != "[lucky enchant deed]") return false;
        if (++tokens > 512 || !next(token) || token.kind != INTEGER ||
            token.value < 0 || token.value > 2) return false;
        const int kind = token.value;
        if (kinds[kind]) return false;
        kinds[kind] = true;
        if (++tokens > 512 || !next(token) || token.kind != TAG ||
            token.text != "[enchant type]") return false;
        if (++tokens > 512 || !next(token) || token.kind != STRING ||
            token.text != (kind == 0 ? "strengthening" :
                           kind == 1 ? "amplify" : "separate")) return false;
        int rows = 0;
        for (;;) {
            if (++tokens > 512 || !next(token)) return false;
            if (token.kind == TAG && token.text == "[/lucky enchant deed]") {
                if (rows == 0) return false;
                break;
            }
            if (token.kind != INTEGER || token.value != rows || rows >= 32)
                return false;
            Row& row = result.rows[kind][rows];
            int* weights[] = {&row.down, &row.stay, &row.up};
            for (int i = 0; i < 3; ++i) {
                if (++tokens > 512 || !next(token) || token.kind != INTEGER ||
                    token.value < 0 || token.value > 100) return false;
                *weights[i] = token.value;
            }
            if (row.down + row.stay + row.up != 100 ||
                (rows == 0 && row.down != 0) ||
                (rows == 31 && row.up != 0)) return false;
            row.present = true;
            ++rows;
        }
    }
    return false;
}

inline bool Resolve(const Table& table, int kind, int level,
                    unsigned roll, int* new_level) {
    // The two currently authored CN tickets explicitly cap targets at +14.
    // The separate/forge table is parsed but has no CMD80 owner here.
    if (!new_level || !table.ready || kind < 0 || kind > 1 ||
        level < 0 || level > 14 || roll >= 100) return false;
    const Row& row = table.rows[kind][level];
    if (!row.present) return false;
    *new_level = roll < static_cast<unsigned>(row.down) ? level - 1 :
                 roll < static_cast<unsigned>(row.down + row.stay) ? level :
                 level + 1;
    return *new_level >= 0 && *new_level < 32;
}

bool ReloadPolicy();
bool ResolveLoaded(int kind, int level, unsigned roll, int* new_level);
bool DrawLoaded(int kind, int level, int* new_level);

// CMD439 mode2 uses the separate table, not CMD80's +/-1 policy. The
// authored coupon never destroys or decreases the weapon's forging level.
inline bool ResolveSeparate(const Table& table, int level, unsigned roll,
                            int* new_level) {
    if (!new_level || !table.ready || level < 0 || level >= 31 || roll >= 100)
        return false;
    const Row& row = table.rows[2][level];
    if (!row.present || row.down != 0 || row.stay < 0 || row.up < 0 ||
        row.stay + row.up != 100) return false;
    *new_level = roll < static_cast<unsigned>(row.stay) ? level : level + 1;
    return true;
}
bool ResolveSeparateLoaded(int level, unsigned roll, int* new_level);
bool DrawSeparateLoaded(int level, int* new_level);

}  // namespace cn_lucky_upgrade

#endif
