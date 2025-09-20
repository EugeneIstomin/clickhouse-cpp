#include <arpa/inet.h>
#include <clickhouse/client.h>
#include <clickhouse/dto/block_view_builder.h>
#include <clickhouse/dto/config.h>
#include <clickhouse/dto/reflect.h>
#include <gtest/gtest.h>

using namespace clickhouse;

namespace clickhouse {

enum class Status8 : int8_t { Ok = 1, Fail = 2 };

struct Row {
    int64_t id;
    std::string name;
    std::optional<int32_t> age;
    std::time_t created_at;
    Int64 created_at64;  // ticks for DateTime64
    std::string payload_json;
    std::vector<uint32_t> scores;
    std::map<std::string, int64_t> tags;
    std::tuple<int32_t, std::string> t;
    Status8 status;
    UUID trace_id;
    in_addr ip4;
    in6_addr ip6;
    std::string key_fixed;
};

template <>
struct dto_fields<Row> {
    using type = Row;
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

TEST(DTOInsertView, BuildBlockComplex) {
    using clickhouse::Row;
    using clickhouse::Status8;

    // Prepare rows
    std::vector<Row> rows;
    rows.resize(2);
    rows[0].id           = 1;
    rows[0].name         = "alice";
    rows[0].age          = 30;
    rows[0].created_at   = 1700000000;
    rows[0].created_at64 = 1700000000LL * 1000;  // ms
    rows[0].payload_json = R"({"k":"v"})";
    rows[0].scores       = {10, 20, 30};
    rows[0].tags         = {{"a", 1}, {"b", 2}};
    rows[0].t            = std::make_tuple(7, std::string("x"));
    rows[0].status       = Status8::Ok;
    rows[0].trace_id     = {0x1111111111111111ULL, 0x2222222222222222ULL};
    rows[0].ip4.s_addr   = htonl(0x7F000001U);  // 127.0.0.1
    inet_pton(AF_INET6, "::1", &rows[0].ip6);
    rows[0].key_fixed = "abcdef";

    rows[1]      = rows[0];
    rows[1].id   = 2;
    rows[1].name = "bob";
    rows[1].age.reset();
    rows[1].scores = {};

    // Config
    FieldConfigMap cfg;
    cfg["status"].enum_items                 = {{"Ok", 1}, {"Fail", 2}};
    cfg["created_at"].timezone               = "UTC";
    cfg["created_at64"].datetime64_precision = 3;
    cfg["payload_json"].string_type_override = "json";
    cfg["key_fixed"].fixed_string_size       = 16;

    // Build block via view (no insertion to server in UT)
    BlockViewBuilder<Row> builder(rows.data(), rows.size(), &cfg);
    Block block = builder.Build();

    // Basic schema checks
    ASSERT_EQ(block.GetColumnCount(), 14u);
    ASSERT_EQ(block.GetRowCount(), 2u);

    // Spot check a few columns' type names
    // id
    EXPECT_EQ(block[0]->Type()->GetName(), std::string("Int64"));
    // name
    EXPECT_EQ(block[1]->Type()->GetName(), std::string("String"));
    // age Nullable(Int32)
    EXPECT_EQ(block[2]->Type()->GetName(), std::string("Nullable(Int32)"));
    // created_at DateTime
    EXPECT_TRUE(block[3]->Type()->GetName().rfind("DateTime", 0) == 0);
    // created_at64 DateTime64
    EXPECT_TRUE(block[4]->Type()->GetName().rfind("DateTime64", 0) == 0);
    // scores Array(UInt32)
    EXPECT_TRUE(block[6]->Type()->GetName().rfind("Array(", 0) == 0);
    // status Enum8
    EXPECT_TRUE(block[9]->Type()->GetName().find("Enum8") != std::string::npos);
    // UUID
    EXPECT_EQ(block[10]->Type()->GetName(), std::string("UUID"));
}
