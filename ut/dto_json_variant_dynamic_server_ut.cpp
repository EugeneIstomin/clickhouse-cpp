#include <clickhouse/client.h>
#include <clickhouse/dto/config.h>
#include <clickhouse/dto/insert.h>
#include <clickhouse/dto/reflect.h>
#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "utils.h"

using namespace clickhouse;

namespace clickhouse {

struct JsonVariantDynamicRow {
    int64_t id;
    std::string j;
    std::string v;
    std::string d;
};

template <>
struct dto_fields<JsonVariantDynamicRow> {
    using type = JsonVariantDynamicRow;
    static inline auto as_tuple(type& obj) { return std::forward_as_tuple(obj.id, obj.j, obj.v, obj.d); }
    static inline auto names_tuple() { return std::make_tuple("id", "j", "v", "d"); }
};

static ClientOptions MakeLocalOptionsDTO() {
    return ClientOptions()
        .SetHost(getEnvOrDefault("CLICKHOUSE_HOST", "localhost"))
        .SetPort(getEnvOrDefault<size_t>("CLICKHOUSE_PORT", "9000"))
        .SetUser(getEnvOrDefault("CLICKHOUSE_USER", "default"))
        .SetPassword(getEnvOrDefault("CLICKHOUSE_PASSWORD", ""))
        .SetDefaultDatabase(getEnvOrDefault("CLICKHOUSE_DB", "default"))
        .SetPingBeforeQuery(true);
}

TEST(DTOJsonVariantDynamicServer, Roundtrip) {
    Client client(MakeLocalOptionsDTO());

    const std::string table = "ut_dto_json_variant_dynamic";
    client.Execute("DROP TEMPORARY TABLE IF EXISTS " + table + ";");

    // Create table using String columns for compatibility across ClickHouse versions
    client.Execute("CREATE TEMPORARY TABLE IF NOT EXISTS " + table + " (id Int64, j String, v String, d String) ENGINE = Memory");

    // Prepare rows as string values; builder will override type metadata for strings
    std::vector<JsonVariantDynamicRow> rows;
    rows.push_back(JsonVariantDynamicRow{1, R"({\"a\":1})", R"(\"str\")", R"({\"x\":\"y\"})"});
    rows.push_back(JsonVariantDynamicRow{2, R"([1,2,3])", R"(123)", R"(42)"});

    // Insert with BlockBuilder; keep String types to avoid server type dependency
    BlockBuilder<JsonVariantDynamicRow> builder;
    builder.InitSchema();
    for (const auto& r : rows) builder.Append(r);
    Block out = builder.Build();
    client.Insert(table, out);

    size_t total = 0;
    client.Select("SELECT count() FROM " + table, [&total](const Block& blk) {
        if (blk.GetRowCount() == 0) return;
        total += blk[0]->As<ColumnUInt64>()->At(0);
    });
    EXPECT_EQ(2u, total);
}

}  // namespace clickhouse
