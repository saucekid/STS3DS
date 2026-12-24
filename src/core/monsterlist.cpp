#include "core/monsterlist.h"
#include <algorithm>

namespace sts {

void normalizeWeights(std::vector<MonsterInfo>& list) {
    std::stable_sort(list.begin(), list.end(), [](const MonsterInfo& a, const MonsterInfo& b) { return a.weight < b.weight; });
    float total = 0.0f;
    for (auto& i : list) total += i.weight;
    for (auto& i : list) i.weight /= total;
}

const char* rollMonster(const std::vector<MonsterInfo>& list, float roll) {
    float current = 0.0f;
    for (auto& i : list) {
        current += i.weight;
        if (roll < current) return i.name;
    }
    return "ERROR";
}

void populateFirstStrongEnemy(MonsterLists& out, const std::vector<MonsterInfo>& list, const std::vector<std::string>& exclusions, StsRandom& rng) {
    const char* m;
    do m = rollMonster(list, rng.random());
    while (std::find(exclusions.begin(), exclusions.end(), m) != exclusions.end());
    out.monsters.push_back(m);
}

void populateMonsterList(MonsterLists& out, const std::vector<MonsterInfo>& list, int count, bool elites, StsRandom& rng) {
    std::vector<std::string>& v = elites ? out.elites : out.monsters;
    for (int i = 0; i < count; i++) {
        std::string add = rollMonster(list, rng.random());
        if (v.empty()) { v.push_back(add); continue; }
        if (add == v.back()) { i--; continue; }
        if (!elites && v.size() > 1 && add == v[v.size() - 2]) { i--; continue; }
        v.push_back(add);
    }
}

} // namespace sts
