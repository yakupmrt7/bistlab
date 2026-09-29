#include "bistlab/core/tick_table.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace bistlab {

std::optional<TickTable> TickTable::create(std::vector<Band> bands) {
    if (bands.empty())
        return std::nullopt;

    std::vector<std::int64_t> base_index;
    base_index.reserve(bands.size());
    std::int64_t base = 0;
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const Band& b = bands[i];
        if (b.tick.raw() <= 0 || b.from.raw() <= 0)
            return std::nullopt;
        if (b.from.raw() % b.tick.raw() != 0)
            return std::nullopt;
        if (i > 0) {
            const Band& prev = bands[i - 1];
            if (b.from <= prev.from)
                return std::nullopt;
            const std::int64_t span = (b.from - prev.from).raw();
            if (span % prev.tick.raw() != 0)
                return std::nullopt;
            base += span / prev.tick.raw();
        }
        base_index.push_back(base);
    }
    return TickTable{std::move(bands), std::move(base_index)};
}

TickTable TickTable::uniform(Price tick, Price lowest) {
    auto table = create({Band{lowest, tick}});
    if (!table) {
        std::cerr << "TickTable::uniform: invalid tick/lowest\n";
        std::abort();
    }
    return *std::move(table);
}

std::size_t TickTable::band_of_price(Price p) const {
    // Last band whose `from` <= p.
    const auto it = std::upper_bound(bands_.begin(), bands_.end(), p,
                                     [](Price v, const Band& b) { return v < b.from; });
    return static_cast<std::size_t>(it - bands_.begin()) - 1;
}

bool TickTable::is_valid(Price p) const {
    if (p < lowest())
        return false;
    const Band& b = bands_[band_of_price(p)];
    return (p - b.from).raw() % b.tick.raw() == 0;
}

Price TickTable::tick_at(Price p) const {
    return bands_[band_of_price(p)].tick;
}

std::int64_t TickTable::index_of(Price p) const {
    const std::size_t i = band_of_price(p);
    return base_index_[i] + (p - bands_[i].from).raw() / bands_[i].tick.raw();
}

Price TickTable::price_at(std::int64_t idx) const {
    const auto it = std::upper_bound(base_index_.begin(), base_index_.end(), idx);
    const auto i = static_cast<std::size_t>(it - base_index_.begin()) - 1;
    return bands_[i].from + Price::from_raw((idx - base_index_[i]) * bands_[i].tick.raw());
}

}  // namespace bistlab
