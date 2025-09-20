#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

#include "clickhouse/columns/array.h"
#include "clickhouse/columns/column.h"
#include "clickhouse/columns/date.h"
#include "clickhouse/columns/map.h"
#include "clickhouse/columns/nullable.h"
#include "clickhouse/columns/numeric.h"
#include "clickhouse/columns/string.h"
#include "clickhouse/columns/tuple.h"
#include "clickhouse/columns/uuid.h"

namespace clickhouse {

// Primary template to map C++ types to ClickHouse Column classes.
template <typename T, typename Enable = void>
struct ColumnClassFor;

// Scalars: signed integers
template <>
struct ColumnClassFor<int8_t> {
    using type = ColumnInt8;
};
template <>
struct ColumnClassFor<int16_t> {
    using type = ColumnInt16;
};
template <>
struct ColumnClassFor<int32_t> {
    using type = ColumnInt32;
};
template <>
struct ColumnClassFor<int64_t> {
    using type = ColumnInt64;
};

// Scalars: unsigned integers
template <>
struct ColumnClassFor<uint8_t> {
    using type = ColumnUInt8;
};
template <>
struct ColumnClassFor<uint16_t> {
    using type = ColumnUInt16;
};
template <>
struct ColumnClassFor<uint32_t> {
    using type = ColumnUInt32;
};
template <>
struct ColumnClassFor<uint64_t> {
    using type = ColumnUInt64;
};

// Bool as UInt8
template <>
struct ColumnClassFor<bool> {
    using type = ColumnUInt8;
};

// Floating point
template <>
struct ColumnClassFor<float> {
    using type = ColumnFloat32;
};
template <>
struct ColumnClassFor<double> {
    using type = ColumnFloat64;
};

// String-like
template <>
struct ColumnClassFor<std::string> {
    using type = ColumnString;
};
template <>
struct ColumnClassFor<std::string_view> {
    using type = ColumnString;
};

// UUID
template <>
struct ColumnClassFor<UUID> {
    using type = ColumnUUID;
};

// Date/time
template <>
struct ColumnClassFor<std::time_t> {
    using type = ColumnDateTime;
};

// Nullable
template <typename T>
struct ColumnClassFor<std::optional<T>> {
    using type = ColumnNullableT<typename ColumnClassFor<T>::type>;
};

// Array / Vector
template <typename T>
struct ColumnClassFor<std::vector<T>> {
    using type = ColumnArrayT<typename ColumnClassFor<T>::type>;
};

// Map
template <typename K, typename V>
struct ColumnClassFor<std::map<K, V>> {
    using type = ColumnMapT<typename ColumnClassFor<K>::type, typename ColumnClassFor<V>::type>;
};

// Tuple (up to 8 elements for convenience; can be extended)
template <typename... Ts>
struct ColumnClassFor<std::tuple<Ts...>> {
    using type = ColumnTupleT<typename ColumnClassFor<Ts>::type...>;
};

// Create typed column instance for C++ value type V
template <typename V>
inline auto CreateTypedColumn() {
    using ColumnType = typename ColumnClassFor<std::decay_t<V>>::type;
    return std::make_shared<ColumnType>();
}

// Append helpers per C++ value type V

// arithmetic ints
template <typename V>
inline auto& AsTyped(ColumnRef& col) {
    using ColumnType = typename ColumnClassFor<std::decay_t<V>>::type;
    return *col->AsStrict<ColumnType>();
}

inline void AppendValue(ColumnRef& col, const int8_t& v) {
    AsTyped<int8_t>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const int16_t& v) {
    AsTyped<int16_t>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const int32_t& v) {
    AsTyped<int32_t>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const int64_t& v) {
    AsTyped<int64_t>(col).Append(v);
}

inline void AppendValue(ColumnRef& col, const uint8_t& v) {
    AsTyped<uint8_t>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const uint16_t& v) {
    AsTyped<uint16_t>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const uint32_t& v) {
    AsTyped<uint32_t>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const uint64_t& v) {
    AsTyped<uint64_t>(col).Append(v);
}

inline void AppendValue(ColumnRef& col, const bool& v) {
    AsTyped<bool>(col).Append(static_cast<uint8_t>(v ? 1 : 0));
}

inline void AppendValue(ColumnRef& col, const float& v) {
    AsTyped<float>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const double& v) {
    AsTyped<double>(col).Append(v);
}

inline void AppendValue(ColumnRef& col, const std::string& v) {
    AsTyped<std::string>(col).Append(v);
}
inline void AppendValue(ColumnRef& col, const std::string_view& v) {
    AsTyped<std::string_view>(col).Append(std::string(v));
}

inline void AppendValue(ColumnRef& col, const UUID& v) {
    AsTyped<UUID>(col).Append(v);
}

inline void AppendValue(ColumnRef& col, const std::time_t& v) {
    AsTyped<std::time_t>(col).Append(v);
}

// optional
template <typename T>
inline void AppendValue(ColumnRef& col, const std::optional<T>& v) {
    using V = std::optional<T>;
    AsTyped<V>(col).Append(v);
}

// vector / array
template <typename T>
inline void AppendValue(ColumnRef& col, const std::vector<T>& v) {
    using V = std::vector<T>;
    AsTyped<V>(col).Append(v);
}

// map
template <typename K, typename V>
inline void AppendValue(ColumnRef& col, const std::map<K, V>& v) {
    using M = std::map<K, V>;
    AsTyped<M>(col).Append(v);
}

// tuple
template <typename... Ts>
inline void AppendValue(ColumnRef& col, const std::tuple<Ts...>& value) {
    using Tpl = std::tuple<Ts...>;
    AsTyped<Tpl>(col).Append(value);
}

// Reserve helper
template <typename V>
inline void ReserveFor(ColumnRef& col, size_t n_rows) {
    col->Reserve(n_rows);
}

}  // namespace clickhouse
