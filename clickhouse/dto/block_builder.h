#pragma once

#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "clickhouse/block.h"
#include "clickhouse/dto/reflect.h"
#include "clickhouse/dto/traits.h"

namespace clickhouse {

// BlockBuilder builds a Block from a DTO type T using dto_fields<T> metadata
template <typename T>
class BlockBuilder {
public:
    using fields = dto_fields<T>;

    BlockBuilder() = default;

    // Initialize columns according to dto_fields names and C++ types
    void InitSchema() {
        if (initialized_) return;

        auto names       = fields::names_tuple();
        constexpr auto N = std::tuple_size_v<decltype(names)>;
        columns_.resize(N);
        names_.resize(N);

        tuple_for_each(names, [&](auto idx, const auto& name) {
            constexpr size_t I = decltype(idx)::value;
            names_[I]          = std::string(name);
        });

        // create columns lazily on first append when we see actual value types
        initialized_ = true;
    }

    // Append a single DTO row
    void Append(const T& row) {
        if (!initialized_) InitSchema();

        auto tuple = fields::as_tuple(const_cast<T&>(row));
        tuple_for_each(tuple, [&](auto idx, auto& pair_like) {
            constexpr size_t I = decltype(idx)::value;
            auto& member_ref   = CLICKHOUSE_DTO_UNPACK_PAIR_FIRST(pair_like);

            if (!columns_[I]) {
                columns_[I] = CreateTypedColumn<std::decay_t<decltype(member_ref)>>();
            }
            AppendValue(columns_[I], member_ref);
        });
        ++rows_;
    }

    // Append a range of DTOs
    template <typename Iter>
    void Append(Iter begin, Iter end) {
        for (auto it = begin; it != end; ++it) Append(*it);
    }

    Block Build() const {
        Block b;
        for (size_t i = 0; i < columns_.size(); ++i) {
            b.AppendColumn(names_[i], columns_[i]);
        }
        return b;
    }

    size_t RowCount() const { return rows_; }

private:
    bool initialized_{false};
    size_t rows_{0};
    std::vector<std::string> names_;
    std::vector<ColumnRef> columns_;
};

}  // namespace clickhouse
