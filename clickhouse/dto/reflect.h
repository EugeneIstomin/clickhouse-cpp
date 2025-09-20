#pragma once

#include <string>
#include <tuple>
#include <utility>

namespace clickhouse {

// Simple reflection via macro declaration on DTO types

// Usage:
// struct User { int64_t id; std::string name; };
// CLICKHOUSE_DTO(User, (id, "id"), (name, "name"));

template <typename T>
struct dto_fields;

// Helper macros to define per-type field tuple and names
#define CLICKHOUSE_DTO(TypeName, /* (field, "col") ... */...)                                                  \
    template <>                                                                                                \
    struct dto_fields<TypeName> {                                                                              \
        using type = TypeName;                                                                                 \
        static inline auto as_tuple(type& obj) { return std::forward_as_tuple(__VA_ARGS__); }                  \
        static inline auto names_tuple() { return std::make_tuple(CLICKHOUSE_DTO_EXTRACT_NAMES __VA_ARGS__); } \
        static constexpr size_t size = std::tuple_size_v<decltype(names_tuple())>;                             \
    };

// Helpers to extract member references and names from pairs like (obj.field, "name")

#define CLICKHOUSE_DTO_TAKE_FIRST(a, b) a
#define CLICKHOUSE_DTO_TAKE_SECOND(a, b) b

#define CLICKHOUSE_DTO_UNPACK_PAIR_FIRST(pair) CLICKHOUSE_DTO_TAKE_FIRST pair
#define CLICKHOUSE_DTO_UNPACK_PAIR_SECOND(pair) CLICKHOUSE_DTO_TAKE_SECOND pair

#define CLICKHOUSE_DTO_EXTRACT_NAMES(...) CLICKHOUSE_DTO_EXTRACT_NAMES_IMPL(__VA_ARGS__)
#define CLICKHOUSE_DTO_EXTRACT_NAMES_IMPL(...) CLICKHOUSE_DTO_FOR_EACH_SECOND(__VA_ARGS__)

// Variadic pair walker producing comma-separated second elements
#define CLICKHOUSE_DTO_FOR_EACH_SECOND(...) CLICKHOUSE_DTO_FOR_EACH_SECOND_(__VA_ARGS__)
#define CLICKHOUSE_DTO_FOR_EACH_SECOND_(first, ...) \
    CLICKHOUSE_DTO_UNPACK_PAIR_SECOND(first)        \
    CLICKHOUSE_DTO_FOR_EACH_SECOND_NEXT(__VA_ARGS__)

#define CLICKHOUSE_DTO_FOR_EACH_SECOND_NEXT(...) \
    CLICKHOUSE_DTO_IF_EMPTY(__VA_ARGS__)(/*empty*/)(, CLICKHOUSE_DTO_FOR_EACH_SECOND_(__VA_ARGS__))

// Detect empty variadic
#define CLICKHOUSE_DTO_IF_EMPTY(...) CLICKHOUSE_DTO_IF_EMPTY_HELPER(__VA_ARGS__, 0, 1)
#define CLICKHOUSE_DTO_IF_EMPTY_HELPER(_1, _2, N, ...) CLICKHOUSE_DTO_IF_EMPTY_##N
#define CLICKHOUSE_DTO_IF_EMPTY_1(t, f) f
#define CLICKHOUSE_DTO_IF_EMPTY_0(t, f) t

// Utilities to iterate at compile-time
template <typename Tuple, typename F, std::size_t... I>
inline void tuple_for_each(Tuple&& t, F&& f, std::index_sequence<I...>) {
    (f(std::integral_constant<std::size_t, I>{}, std::get<I>(t)), ...);
}

template <typename Tuple, typename F>
inline void tuple_for_each(Tuple&& t, F&& f) {
    constexpr auto N = std::tuple_size_v<std::remove_reference_t<Tuple>>;
    tuple_for_each(std::forward<Tuple>(t), std::forward<F>(f), std::make_index_sequence<N>{});
}

}  // namespace clickhouse
