#pragma once
#include <algorithm>
#include <cstddef>
#include <list>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace studio {
// Historical entries are bounded. The currently visible working set is pinned.
template <class Key, class Value> class LruCache {
    using List = std::list<std::pair<Key, Value>>;
    List order;
    std::unordered_map<Key, typename List::iterator> entries;
    std::unordered_set<Key> protected_keys;
    std::size_t limit, removed = 0;
    void trim() {
        const auto capacity = std::max(limit, protected_keys.size());
        while (entries.size() > capacity) {
            auto candidate = order.end();
            do {
                --candidate;
            } while (candidate != order.begin() && protected_keys.contains(candidate->first));
            if (protected_keys.contains(candidate->first))
                break;
            entries.erase(candidate->first);
            order.erase(candidate);
            ++removed;
        }
    }

  public:
    explicit LruCache(std::size_t capacity) : limit(capacity) {}
    LruCache(const LruCache&) = delete;
    LruCache& operator=(const LruCache&) = delete;
    Value* find(const Key& key) {
        const auto it = entries.find(key);
        if (it == entries.end())
            return nullptr;
        order.splice(order.begin(), order, it->second);
        // ComPtr overloads operator& for output parameters and can release the cached bitmap.
        return std::addressof(it->second->second);
    }
    bool contains(const Key& key) const { return entries.contains(key); }
    void insert(Key key, Value value) {
        if (auto* existing = find(key)) {
            *existing = std::move(value);
            return;
        }
        order.emplace_front(std::move(key), std::move(value));
        entries.emplace(order.front().first, order.begin());
        trim();
    }
    void protect(std::unordered_set<Key> keys) {
        protected_keys = std::move(keys);
        trim();
    }
    void clear() {
        entries.clear();
        order.clear();
        protected_keys.clear();
    }
    std::size_t size() const { return entries.size(); }
    std::size_t evictions() const { return removed; }
};
} // namespace studio
