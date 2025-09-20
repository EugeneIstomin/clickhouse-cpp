#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace clickhouse {

struct EnumItemConfig {
    std::string name;
    int16_t value;
};

struct FieldConfig {
    // FixedString(N)
    std::optional<size_t> fixed_string_size;

    // DateTime timezone
    std::optional<std::string> timezone;

    // DateTime64 precision
    std::optional<size_t> datetime64_precision;

    // Decimal precision/scale; width inferred from DTO member type
    std::optional<size_t> decimal_precision;
    std::optional<size_t> decimal_scale;

    // Enum mapping (required to emit Enum8/Enum16 type)
    std::vector<EnumItemConfig> enum_items;  // choose Enum8 vs Enum16 by underlying type size

    // String type overrides: "json", "variant", "dynamic"
    std::optional<std::string> string_type_override;
};

// map column name -> config
using FieldConfigMap = std::map<std::string, FieldConfig>;

}  // namespace clickhouse
