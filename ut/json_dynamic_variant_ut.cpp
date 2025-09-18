#include <clickhouse/base/input.h>
#include <clickhouse/base/output.h>
#include <clickhouse/base/wire_format.h>
#include <clickhouse/columns/factory.h>
#include <clickhouse/columns/json.h>
#include <gtest/gtest.h>

using namespace clickhouse;

TEST(JSON_Dynamic_Variant, JSON_WriteRead_Buffer) {
    auto col = std::make_shared<ColumnJSON>();
    col->Append(R"({"a":1})");
    col->Append(R"({"b":"x"})");

    char buffer[256] = {0};
    {
        ArrayOutput out(buffer, sizeof(buffer));
        EXPECT_NO_THROW(col->Save(&out));
    }

    // Load back into ColumnJSON
    {
        ArrayInput in(buffer, sizeof(buffer));
        auto back = std::make_shared<ColumnJSON>();
        ASSERT_TRUE(back->Load(&in, col->Size()));
        EXPECT_EQ(col->Size(), back->Size());
    }

    // Load back into a simple string column by skipping the prefix
    ArrayInput in(buffer, sizeof(buffer));
    uint64_t version = 0;
    // JSON SavePrefix wrote fixed uint64 version
    EXPECT_TRUE(WireFormat::ReadFixed(in, &version));
    EXPECT_EQ(1u, version);

    auto strCol = std::make_shared<ColumnString>();
    ASSERT_TRUE(strCol->Load(&in, col->Size()));

    ASSERT_EQ(col->Size(), strCol->Size());
    EXPECT_EQ(col->Slice(0, 1)->As<ColumnJSON>()->Size(), 1u);  // basic sanity
}

TEST(JSON_Dynamic_Variant, Variant_WriteRead_Roundtrip) {
    auto col = std::make_shared<ColumnVariant>();
    col->Append("42");
    col->Append("\"str\"");

    char buffer[128] = {0};
    {
        ArrayOutput out(buffer, sizeof(buffer));
        EXPECT_NO_THROW(col->Save(&out));
    }
    ArrayInput in(buffer, sizeof(buffer));
    auto back = std::make_shared<ColumnVariant>();
    ASSERT_TRUE(back->Load(&in, col->Size()));
    EXPECT_EQ(col->Size(), back->Size());
}

TEST(JSON_Dynamic_Variant, Dynamic_WriteRead_Roundtrip) {
    auto col = std::make_shared<ColumnDynamic>();
    col->Append("null");
    col->Append("true");

    char buffer[128] = {0};
    {
        ArrayOutput out(buffer, sizeof(buffer));
        EXPECT_NO_THROW(col->Save(&out));
    }
    ArrayInput in(buffer, sizeof(buffer));
    auto back = std::make_shared<ColumnDynamic>();
    ASSERT_TRUE(back->Load(&in, col->Size()));
    EXPECT_EQ(col->Size(), back->Size());
}

TEST(JSON_Dynamic_Variant, Factory_Create) {
    auto j = CreateColumnByType("JSON");
    ASSERT_NE(nullptr, j);
    EXPECT_EQ(Type::JSON, j->Type()->GetCode());

    auto v = CreateColumnByType("Variant");
    ASSERT_NE(nullptr, v);
    EXPECT_EQ(Type::Variant, v->Type()->GetCode());

    auto d = CreateColumnByType("Dynamic");
    ASSERT_NE(nullptr, d);
    EXPECT_EQ(Type::Dynamic, d->Type()->GetCode());
}
