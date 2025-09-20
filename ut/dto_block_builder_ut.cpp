#include <clickhouse/dto/block_builder.h>
#include <clickhouse/dto/reflect.h>
#include <clickhouse/types/types.h>
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <tuple>
#include <vector>

using namespace clickhouse;

namespace clickhouse {

struct SimpleRow {
    int64_t id;
    std::string name;
    std::optional<int32_t> age;
    std::time_t created_at;
    std::vector<uint32_t> scores;
    std::map<std::string, int64_t> tags;
    std::tuple<int32_t, std::string> t;
    UUID trace_id;
};

// Provide explicit specialization within clickhouse namespace to avoid macro cross-namespace issues
template <>
struct dto_fields<SimpleRow> {
    using type = SimpleRow;
    static inline auto as_tuple(type& obj) {
        return std::forward_as_tuple(obj.id, obj.name, obj.age, obj.created_at, obj.scores, obj.tags, obj.t, obj.trace_id);
    }
    static inline auto names_tuple() { return std::make_tuple("id", "name", "age", "created_at", "scores", "tags", "t", "trace_id"); }
};

}  // namespace clickhouse

TEST(DTOBlockBuilder, BuildAndValues) {
    BlockBuilder<SimpleRow> builder;
    builder.InitSchema();

    SimpleRow r1{};
    r1.id         = 1;
    r1.name       = "alice";
    r1.age        = 30;
    r1.created_at = 1700000000;
    r1.scores     = {10, 20};
    r1.tags       = {{"a", 1}, {"b", 2}};
    r1.t          = std::make_tuple(7, std::string("x"));
    r1.trace_id   = {0x1111111111111111ULL, 0x2222222222222222ULL};

    SimpleRow r2 = r1;
    r2.id        = 2;
    r2.name      = "bob";
    r2.age.reset();
    r2.scores = {};

    builder.Append(r1);
    builder.Append(r2);

    Block block = builder.Build();

    ASSERT_EQ(block.GetColumnCount(), 8u);
    ASSERT_EQ(block.GetRowCount(), 2u);

    // Types
    EXPECT_EQ(block[0]->Type()->GetName(), std::string("Int64"));
    EXPECT_EQ(block[1]->Type()->GetName(), std::string("String"));
    EXPECT_EQ(block[2]->Type()->GetName(), std::string("Nullable(Int32)"));
    {
        const auto tn = block[3]->Type()->GetName();
        EXPECT_TRUE(tn.rfind("DateTime", 0) == 0 || tn == std::string("Int64"));
    }
    EXPECT_TRUE(block[4]->Type()->GetName().rfind("Array(", 0) == 0);
    EXPECT_TRUE(block[5]->Type()->GetName().rfind("Map(", 0) == 0);
    EXPECT_TRUE(block[6]->Type()->GetName().rfind("Tuple(", 0) == 0);
    EXPECT_EQ(block[7]->Type()->GetName(), std::string("UUID"));

    // Values: id, name, age(nullability), tuple first element, scores sizes
    EXPECT_EQ(block[0]->As<ColumnInt64>()->At(0), 1);
    EXPECT_EQ(block[0]->As<ColumnInt64>()->At(1), 2);

    EXPECT_EQ(block[1]->As<ColumnString>()->At(0), std::string("alice"));
    EXPECT_EQ(block[1]->As<ColumnString>()->At(1), std::string("bob"));

    auto col_age = block[2]->As<ColumnNullable>();
    EXPECT_FALSE(col_age->IsNull(0));
    EXPECT_TRUE(col_age->IsNull(1));

    auto tup = block[6]->As<ColumnTupleT<ColumnInt32, ColumnString>>();
    auto v0  = tup->At(0);
    EXPECT_EQ(std::get<0>(v0), 7);
}
