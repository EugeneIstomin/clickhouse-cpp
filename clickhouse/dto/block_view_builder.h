#pragma once

#include <string>
#include <tuple>
#include <vector>

#include "clickhouse/block.h"
#include "clickhouse/dto/config.h"
#include "clickhouse/dto/reflect.h"
#include "clickhouse/dto/view_columns.h"

namespace clickhouse {

// Build Block with view columns over contiguous DTO memory (zero-copy for numeric, string-view)
template <typename T>
class BlockViewBuilder {
public:
    using fields = dto_fields<T>;

    BlockViewBuilder(const T* data, size_t size, const FieldConfigMap* config = nullptr) : data_(data), size_(size), cfg_(config) {}

    Block Build() const {
        Block b;
        auto row0  = const_cast<T&>(data_[0]);
        auto tuple = fields::as_tuple(row0);
        auto names = fields::names_tuple();
        size_t idx = 0;

        tuple_for_each(tuple, [&](auto i, auto& pair_like) {
            constexpr size_t I = decltype(i)::value;
            const auto& name   = std::get<I>(names);
            auto& member_ref   = pair_like;

            ColumnRef col;
            const FieldConfig* fcfg = nullptr;
            if (cfg_) {
                auto it = cfg_->find(std::string(name));
                if (it != cfg_->end()) fcfg = &it->second;
            }

            // Config-driven DateTime/DateTime64 overrides should take precedence (avoid time_t aliasing issues)
            if (fcfg && fcfg->datetime64_precision) {
                col = std::make_shared<ColumnDateTime64View>(*fcfg->datetime64_precision, MakeAccessor(data_, member_ref), size_,
                                                             fcfg->timezone.value_or(""));
            } else if (fcfg && fcfg->timezone) {
                col = std::make_shared<ColumnDateTimeView>(MakeAccessor(data_, member_ref), size_, *fcfg->timezone);
            } else if constexpr (std::is_same_v<std::decay_t<decltype(member_ref)>, std::string> ||
                                 std::is_same_v<std::decay_t<decltype(member_ref)>, std::string_view>) {
                if (fcfg && fcfg->fixed_string_size) {
                    col = std::make_shared<ColumnFixedStringView<std::decay_t<decltype(member_ref)>>>(
                        *fcfg->fixed_string_size, MakeAccessor(data_, member_ref), size_);
                } else {
                    TypeRef string_type = Type::CreateString();
                    if (fcfg && fcfg->string_type_override) {
                        const auto& kind = *fcfg->string_type_override;
                        if (kind == "json") {
                            string_type = Type::CreateJSON();
                        } else if (kind == "variant") {
                            string_type = Type::CreateVariant();
                        } else if (kind == "dynamic") {
                            string_type = Type::CreateDynamic();
                        }
                    }
                    col = std::make_shared<ColumnStringView<std::decay_t<decltype(member_ref)>>>(string_type,
                                                                                                 MakeAccessor(data_, member_ref), size_);
                }
            } else if constexpr (is_optional_v<std::decay_t<decltype(member_ref)>>) {
                using Opt = std::decay_t<decltype(member_ref)>;
                using M   = typename Opt::value_type;
                TypeRef nested;
                if constexpr (std::is_same_v<M, std::string> || std::is_same_v<M, std::string_view>) {
                    nested = Type::CreateString();
                } else {
                    nested = Type::CreateSimple<M>();
                }
                col = std::make_shared<ColumnNullableView<M>>(nested, MakeAccessor(data_, member_ref), size_);
            } else if constexpr (is_vector_v<std::decay_t<decltype(member_ref)>>) {
                using Cont = std::decay_t<decltype(member_ref)>;
                using Elem = typename Cont::value_type;
                TypeRef nested;
                if constexpr (std::is_same_v<Elem, std::string> || std::is_same_v<Elem, std::string_view>) {
                    nested = Type::CreateString();
                } else {
                    nested = Type::CreateSimple<Elem>();
                }
                col = std::make_shared<ColumnArrayView<Cont, Elem>>(nested, MakeAccessor(data_, member_ref), size_);
            } else if constexpr (is_map_v<std::decay_t<decltype(member_ref)>>) {
                using Map = std::decay_t<decltype(member_ref)>;
                using K   = typename Map::key_type;
                using V   = typename Map::mapped_type;
                TypeRef kt;
                TypeRef vt;
                if constexpr (std::is_same_v<K, std::string> || std::is_same_v<K, std::string_view>) {
                    kt = Type::CreateString();
                } else {
                    kt = Type::CreateSimple<K>();
                }
                if constexpr (std::is_same_v<V, std::string> || std::is_same_v<V, std::string_view>) {
                    vt = Type::CreateString();
                } else {
                    vt = Type::CreateSimple<V>();
                }
                col = std::make_shared<ColumnMapView<Map, K, V>>(kt, vt, MakeAccessor(data_, member_ref), size_);
            } else if constexpr (is_tuple_v<std::decay_t<decltype(member_ref)>>) {
                auto children = BuildTuple(member_ref);
                col           = std::make_shared<ColumnTupleView>(std::move(children));
            } else if constexpr (std::is_same_v<std::decay_t<decltype(member_ref)>, UUID>) {
                col = std::make_shared<ColumnUUIDView>(MakeAccessor(data_, member_ref), size_);
            } else if constexpr (std::is_same_v<std::decay_t<decltype(member_ref)>, in6_addr>) {
                col = std::make_shared<ColumnIPv6View>(MakeAccessor(data_, member_ref), size_);
            } else if constexpr (std::is_same_v<std::decay_t<decltype(member_ref)>, in_addr> ||
                                 std::is_same_v<std::decay_t<decltype(member_ref)>, uint32_t>) {
                using Mem = std::decay_t<decltype(member_ref)>;
                col       = std::make_shared<ColumnIPv4View<Mem>>(MakeAccessor(data_, member_ref), size_);
            } else if constexpr (std::is_same_v<std::decay_t<decltype(member_ref)>, Int64> ||
                                 std::is_same_v<std::decay_t<decltype(member_ref)>, int64_t>) {
                // Default mapping for 64-bit integers (no config) is numeric
                using M = std::decay_t<decltype(member_ref)>;
                col     = std::make_shared<ColumnNumericView<M>>(Type::CreateSimple<M>(), MakeAccessor(data_, member_ref), size_);
            } else if constexpr (std::is_same_v<std::decay_t<decltype(member_ref)>, std::time_t>) {
                // Default mapping for declared std::time_t (no config). If aliases collide, int64 branch above wins.
                col = std::make_shared<ColumnDateTimeView>(MakeAccessor(data_, member_ref), size_);
            } else if constexpr (std::is_enum_v<std::decay_t<decltype(member_ref)>> ||
                                 std::is_same_v<std::decay_t<decltype(member_ref)>, int8_t> ||
                                 std::is_same_v<std::decay_t<decltype(member_ref)>, int16_t>) {
                using Mem = std::decay_t<decltype(member_ref)>;
                if (fcfg && !fcfg->enum_items.empty()) {
                    std::vector<Type::EnumItem> items;
                    items.reserve(fcfg->enum_items.size());
                    for (auto& it : fcfg->enum_items) items.emplace_back(it.name, it.value);

                    if constexpr (std::is_enum_v<Mem>) {
                        using Under = std::underlying_type_t<Mem>;
                        if constexpr (sizeof(Under) == 1) {
                            col = std::make_shared<ColumnEnumView<Mem, int8_t>>(Type::CreateEnum8(items), MakeAccessor(data_, member_ref),
                                                                                size_);
                        } else if constexpr (sizeof(Under) == 2) {
                            col = std::make_shared<ColumnEnumView<Mem, int16_t>>(Type::CreateEnum16(items), MakeAccessor(data_, member_ref),
                                                                                 size_);
                        } else {
                            static_assert(sizeof(Under) == 1 || sizeof(Under) == 2, "Unsupported enum underlying type size");
                        }
                    } else if constexpr (std::is_same_v<Mem, int8_t>) {
                        col = std::make_shared<ColumnEnumView<int8_t, int8_t>>(Type::CreateEnum8(items), MakeAccessor(data_, member_ref),
                                                                               size_);
                    } else if constexpr (std::is_same_v<Mem, int16_t>) {
                        col = std::make_shared<ColumnEnumView<int16_t, int16_t>>(Type::CreateEnum16(items), MakeAccessor(data_, member_ref),
                                                                                 size_);
                    }
                } else {
                    // No enum mapping provided; fallback to numeric
                    if constexpr (std::is_same_v<Mem, int8_t> || std::is_same_v<Mem, int16_t>) {
                        col = std::make_shared<ColumnNumericView<Mem>>(Type::CreateSimple<Mem>(), MakeAccessor(data_, member_ref), size_);
                    } else {
                        using Under = std::underlying_type_t<Mem>;
                        col =
                            std::make_shared<ColumnNumericView<Under>>(Type::CreateSimple<Under>(), MakeAccessor(data_, member_ref), size_);
                    }
                }
            } else if constexpr (std::is_arithmetic_v<std::decay_t<decltype(member_ref)>>) {
                using M = std::decay_t<decltype(member_ref)>;
                col     = std::make_shared<ColumnNumericView<M>>(Type::CreateSimple<M>(), MakeAccessor(data_, member_ref), size_);
            } else {
                static_assert(sizeof(member_ref) == 0, "Unsupported DTO member type for view builder");
            }
            // No post-construction type override needed; handled in string branch above

            std::string col_name = std::string(name);
            // debug print
            std::fprintf(stderr, "DTO col %s => %s\n", col_name.c_str(), col->Type()->GetName().c_str());

            b.AppendColumn(std::move(col_name), col);
            idx++;
        });
        return b;
    }

private:
    template <typename TOpt>
    struct is_optional : std::false_type {};
    template <typename U>
    struct is_optional<std::optional<U>> : std::true_type {};
    template <typename TOpt>
    static constexpr bool is_optional_v = is_optional<TOpt>::value;

    template <typename TVec>
    struct is_vector : std::false_type {};
    template <typename U, typename A>
    struct is_vector<std::vector<U, A>> : std::true_type {};
    template <typename TVec>
    static constexpr bool is_vector_v = is_vector<TVec>::value;

    template <typename TMap>
    struct is_map : std::false_type {};
    template <typename K, typename V, typename C, typename A>
    struct is_map<std::map<K, V, C, A>> : std::true_type {};
    template <typename TMap>
    static constexpr bool is_map_v = is_map<TMap>::value;

    template <typename Tpl>
    struct is_tuple : std::false_type {};
    template <typename... Ts>
    struct is_tuple<std::tuple<Ts...>> : std::true_type {};
    template <typename Tpl>
    static constexpr bool is_tuple_v = is_tuple<Tpl>::value;

    template <typename Tuple>
    std::vector<ColumnRef> BuildTuple(Tuple& value) const {
        std::vector<ColumnRef> children;
        children.reserve(std::tuple_size_v<Tuple>);
        tuple_for_each(value, [&](auto /*idx*/, auto& el) {
            using E = std::decay_t<decltype(el)>;
            if constexpr (std::is_same_v<E, std::string> || std::is_same_v<E, std::string_view>) {
                children.push_back(std::make_shared<ColumnStringView<E>>(MakeAccessor(data_, el), size_));
            } else if constexpr (std::is_arithmetic_v<E>) {
                children.push_back(std::make_shared<ColumnNumericView<E>>(Type::CreateSimple<E>(), MakeAccessor(data_, el), size_));
            } else {
                static_assert(sizeof(E) == 0, "Unsupported tuple element type");
            }
        });
        return children;
    }

    const T* data_;
    size_t size_;
    const FieldConfigMap* cfg_;
};

}  // namespace clickhouse
