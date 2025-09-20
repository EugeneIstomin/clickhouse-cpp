#pragma once

#include <string>
#include <vector>

#include "clickhouse/client.h"
#include "clickhouse/dto/block_view_builder.h"

namespace clickhouse {

template <typename T>
inline void InsertDTOView(Client& client, const std::string& table, const T* data, size_t size,
                          const std::string& query_id = Query::default_query_id) {
    BlockViewBuilder<T> builder(data, size);
    auto block = builder.Build();
    client.Insert(table, query_id, block);
}

template <typename T>
inline void InsertDTOView(Client& client, const std::string& table, const std::vector<T>& rows,
                          const std::string& query_id = Query::default_query_id) {
    InsertDTOView(client, table, rows.data(), rows.size(), query_id);
}

}  // namespace clickhouse
