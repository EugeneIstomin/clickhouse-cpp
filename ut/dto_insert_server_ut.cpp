#include <clickhouse/client.h>
#include <clickhouse/dto/insert.h>
#include <clickhouse/dto/reflect.h>
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "utils.h"

using namespace clickhouse;

namespace clickhouse {

struct BasicRow {
    int64_t id;
    std::string name;
    std::optional<int32_t> age;
};

template <>
struct dto_fields<BasicRow> {
    using type = BasicRow;
    static inline auto as_tuple(type& obj) { return std::forward_as_tuple(obj.id, obj.name, obj.age); }
    static inline auto names_tuple() { return std::make_tuple("id", "name", "age"); }
};

ClientOptions MakeLocalOptions() {
    return ClientOptions()
        .SetHost(getEnvOrDefault("CLICKHOUSE_HOST", "localhost"))
        .SetPort(getEnvOrDefault<size_t>("CLICKHOUSE_PORT", "9000"))
        .SetUser(getEnvOrDefault("CLICKHOUSE_USER", "default"))
        .SetPassword(getEnvOrDefault("CLICKHOUSE_PASSWORD", ""))
        .SetDefaultDatabase(getEnvOrDefault("CLICKHOUSE_DB", "default"))
        .SetPingBeforeQuery(true);
}

}  // namespace clickhouse

TEST(DTOInsertServer, RoundtripBasic) {
    Client client(MakeLocalOptions());

    const std::string table = "ut_dto_insert_basic";
    client.Execute("DROP TEMPORARY TABLE IF EXISTS " + table + ";");
    client.Execute("CREATE TEMPORARY TABLE IF NOT EXISTS " + table + " (id Int64, name String, age Nullable(Int32)) ENGINE = Memory");

    std::vector<BasicRow> rows;
    rows.push_back(BasicRow{1, "alice", 30});
    rows.push_back(BasicRow{2, "bob", std::nullopt});

    ASSERT_NO_THROW(InsertDTOs(client, table, rows));

    size_t total = 0;
    client.Select("SELECT id, name, age FROM " + table + " ORDER BY id", [&total](const Block& b) {
        if (b.GetRowCount() == 0) return;
        ASSERT_EQ(3u, b.GetColumnCount());
        total += b.GetRowCount();
    });
    EXPECT_EQ(2u, total);
}
