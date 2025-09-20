#pragma once

#include <string>
#include <vector>

#include "clickhouse/client.h"
#include "clickhouse/dto/block_builder.h"

namespace clickhouse {

template <typename T>
inline void InsertDTOs(Client& client, const std::string& table, const std::vector<T>& rows,
                       const std::string& query_id = Query::default_query_id) {
    BlockBuilder<T> builder;
    builder.InitSchema();
    builder.Append(rows.begin(), rows.end());
    auto block = builder.Build();
    client.Insert(table, query_id, block);
}

}  // namespace clickhouse
