#include <arpa/inet.h>
#include <clickhouse/client.h>
#include <clickhouse/dto/block_view_builder.h>
#include <clickhouse/dto/config.h>
#include <clickhouse/dto/reflect.h>
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "utils.h"

using namespace clickhouse;

namespace clickhouse {

enum class Status8View : int8_t { Ok = 1, Fail = 2 };

struct ViewRow {
    int64_t id;
    std::string name;
    std::optional<int32_t> age;
    std::time_t created_at;
    Int64 created_at64;  // ticks for DateTime64
    std::string payload_json;
    std::vector<uint32_t> scores;
    std::map<std::string, int64_t> tags;
    std::tuple<int32_t, std::string> t;
    Status8View status;
    UUID trace_id;
    in_addr ip4;
    in6_addr ip6;
    std::string key_fixed;
};

template <>
struct dto_fields<ViewRow> {
    using type = ViewRow;
    static inline auto as_tuple(type& obj) {
        return std::forward_as_tuple(obj.id, obj.name, obj.age, obj.created_at, obj.created_at64, obj.payload_json, obj.scores, obj.tags,
                                     obj.t, obj.status, obj.trace_id, obj.ip4, obj.ip6, obj.key_fixed);
    }
    static inline auto names_tuple() {
        return std::make_tuple("id", "name", "age", "created_at", "created_at64", "payload_json", "scores", "tags", "t", "status",
                               "trace_id", "ip4", "ip6", "key_fixed");
    }
};

}  // namespace clickhouse

static ClientOptions MakeLocalOptionsView() {
    return ClientOptions()
        .SetHost(getEnvOrDefault("CLICKHOUSE_HOST", "localhost"))
        .SetPort(getEnvOrDefault<size_t>("CLICKHOUSE_PORT", "9000"))
        .SetUser(getEnvOrDefault("CLICKHOUSE_USER", "default"))
        .SetPassword(getEnvOrDefault("CLICKHOUSE_PASSWORD", ""))
        .SetDefaultDatabase(getEnvOrDefault("CLICKHOUSE_DB", "default"))
        .SetPingBeforeQuery(true);
}

TEST(DTOInsertViewServer, RoundtripComplexView) {
    using clickhouse::Status8View;
    using clickhouse::ViewRow;

    Client client(MakeLocalOptionsView());

    const std::string table = "ut_dto_view_insert";
    client.Execute("DROP TEMPORARY TABLE IF EXISTS " + table + ";");
    client.Execute(
        "CREATE TEMPORARY TABLE IF NOT EXISTS " + table +
        " (id Int64, name String, age Nullable(Int32), created_at DateTime('UTC'), created_at64 DateTime64(3), payload_json JSON,"
        " scores Array(UInt32), tags Map(String, Int64), t Tuple(Int32, String), status Enum8('Ok' = 1, 'Fail' = 2),"
        " trace_id UUID, ip4 IPv4, ip6 IPv6, key_fixed FixedString(16)) ENGINE = Memory");

    std::vector<ViewRow> rows(2);
    rows[0].id           = 1;
    rows[0].name         = "alice";
    rows[0].age          = 30;
    rows[0].created_at   = 1700000000;
    rows[0].created_at64 = 1700000000LL * 1000;  // ms
    rows[0].payload_json = R"({"k":"v"})";
    rows[0].scores       = {10, 20, 30};
    rows[0].tags         = {{"a", 1}, {"b", 2}};
    rows[0].t            = std::make_tuple(7, std::string("x"));
    rows[0].status       = Status8View::Ok;
    rows[0].trace_id     = {0x1111111111111111ULL, 0x2222222222222222ULL};
    rows[0].ip4.s_addr   = htonl(0x7F000001U);  // 127.0.0.1
    inet_pton(AF_INET6, "::1", &rows[0].ip6);
    rows[0].key_fixed = "abcdef";

    rows[1]      = rows[0];
    rows[1].id   = 2;
    rows[1].name = "bob";
    rows[1].age.reset();
    rows[1].scores = {};

    FieldConfigMap cfg;
    cfg["status"].enum_items                 = {{"Ok", 1}, {"Fail", 2}};
    cfg["created_at"].timezone               = "UTC";
    cfg["created_at64"].datetime64_precision = 3;
    cfg["payload_json"].string_type_override = "json";
    cfg["key_fixed"].fixed_string_size       = 16;

    BlockViewBuilder<ViewRow> builder(rows.data(), rows.size(), &cfg);
    Block block = builder.Build();
    client.Insert(table, block);

    size_t total = 0;
    client.Select("SELECT count() FROM " + table, [&total](const Block& b) {
        if (b.GetRowCount() == 0) return;
        total += b[0]->As<ColumnUInt64>()->At(0);
    });
    EXPECT_EQ(2u, total);
}
