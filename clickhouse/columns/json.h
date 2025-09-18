#pragma once

#include "../base/wire_format.h"
#include "column.h"
#include "numeric.h"
#include "string.h"
#include "tuple.h"

namespace clickhouse {

/**
 * Write-only helpers for JSON, Variant, and Dynamic types.
 *
 * Implementation stores values as strings and writes them using
 * the same body encoding as ColumnString. Type codes are preserved
 * to match server-side schema during INSERT with Native format.
 *
 * Reading is not implemented beyond minimal compatibility.
 */
class ColumnJSON : public Column {
public:
    using ValueType = std::string_view;

    ColumnJSON() : Column(Type::CreateJSON()), data_(std::make_shared<ColumnString>()) {}

    // Convenience append for string-like values
    inline void Append(std::string_view str) { data_->Append(str); }
    inline void Append(const char* str) { data_->Append(str); }
    inline void Append(std::string&& str) { data_->Append(std::move(str)); }
    inline void AppendNoManagedLifetime(std::string_view str) { data_->AppendNoManagedLifetime(str); }

public:  // Column interface
    void Reserve(size_t new_cap) override { data_->Reserve(new_cap); }

    void Append(ColumnRef column) override {
        if (auto col = column->As<ColumnJSON>()) {
            data_->Append(col->data_);
            return;
        }
        if (auto col_str = column->As<ColumnString>()) {
            data_->Append(col_str);
            return;
        }
    }

    bool LoadPrefix(InputStream* input, size_t /*rows*/) override {
        // JSON v1: write/read a 64-bit serialize version prefix.
        // For write-only use cases reading may not be required,
        // but accept and ignore the prefix if present.
        uint64_t serialize_version = 0;
        (void)WireFormat::ReadFixed(*input, &serialize_version);
        return true;
    }

    bool LoadBody(InputStream* input, size_t rows) override { return data_->LoadBody(input, rows); }

    void SavePrefix(OutputStream* output) override {
        // Match clickhouse-connect behavior: write json_serialization_format (default 1)
        const uint64_t serialize_version = 1;
        WireFormat::WriteFixed(*output, serialize_version);
    }

    void SaveBody(OutputStream* output) override { data_->SaveBody(output); }

    void Clear() override { data_->Clear(); }

    size_t Size() const override { return data_->Size(); }

    ColumnRef Slice(size_t begin, size_t len) const override {
        auto sliced   = std::make_shared<ColumnJSON>();
        sliced->data_ = data_->Slice(begin, len)->AsStrict<ColumnString>();
        return sliced;
    }

    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnJSON>(); }

    void Swap(Column& other) override {
        auto& col = dynamic_cast<ColumnJSON&>(other);
        data_.swap(col.data_);
    }

    ItemView GetItem(size_t index) const override { return data_->GetItem(index); }

private:
    std::shared_ptr<ColumnString> data_;
};

class ColumnVariant : public Column {
public:
    using ValueType = std::string_view;

    ColumnVariant() : Column(Type::CreateVariant()), data_(std::make_shared<ColumnString>()) {}

    inline void Append(std::string_view str) { data_->Append(str); }
    inline void Append(const char* str) { data_->Append(str); }
    inline void Append(std::string&& str) { data_->Append(std::move(str)); }
    inline void AppendNoManagedLifetime(std::string_view str) { data_->AppendNoManagedLifetime(str); }

public:
    void Reserve(size_t new_cap) override { data_->Reserve(new_cap); }

    void Append(ColumnRef column) override {
        if (auto col = column->As<ColumnVariant>()) {
            data_->Append(col->data_);
            return;
        }
        if (auto col_str = column->As<ColumnString>()) {
            data_->Append(col_str);
            return;
        }
    }

    bool LoadPrefix(InputStream* /*input*/, size_t /*rows*/) override { return true; }
    bool LoadBody(InputStream* input, size_t rows) override { return data_->LoadBody(input, rows); }
    void SaveBody(OutputStream* output) override { data_->SaveBody(output); }
    void Clear() override { data_->Clear(); }
    size_t Size() const override { return data_->Size(); }
    ColumnRef Slice(size_t begin, size_t len) const override {
        auto sliced   = std::make_shared<ColumnVariant>();
        sliced->data_ = data_->Slice(begin, len)->AsStrict<ColumnString>();
        return sliced;
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnVariant>(); }
    void Swap(Column& other) override {
        auto& col = dynamic_cast<ColumnVariant&>(other);
        data_.swap(col.data_);
    }

    ItemView GetItem(size_t index) const override { return data_->GetItem(index); }

private:
    std::shared_ptr<ColumnString> data_;
};

class ColumnDynamic : public Column {
public:
    using ValueType = std::string_view;

    ColumnDynamic() : Column(Type::CreateDynamic()), data_(std::make_shared<ColumnString>()) {}

    inline void Append(std::string_view str) { data_->Append(str); }
    inline void Append(const char* str) { data_->Append(str); }
    inline void Append(std::string&& str) { data_->Append(std::move(str)); }
    inline void AppendNoManagedLifetime(std::string_view str) { data_->AppendNoManagedLifetime(str); }

public:
    void Reserve(size_t new_cap) override { data_->Reserve(new_cap); }
    void Append(ColumnRef column) override {
        if (auto col = column->As<ColumnDynamic>()) {
            data_->Append(col->data_);
            return;
        }
        if (auto col_str = column->As<ColumnString>()) {
            data_->Append(col_str);
            return;
        }
    }
    bool LoadPrefix(InputStream* /*input*/, size_t /*rows*/) override { return true; }
    bool LoadBody(InputStream* input, size_t rows) override { return data_->LoadBody(input, rows); }
    void SaveBody(OutputStream* output) override { data_->SaveBody(output); }
    void Clear() override { data_->Clear(); }
    size_t Size() const override { return data_->Size(); }
    ColumnRef Slice(size_t begin, size_t len) const override {
        auto sliced   = std::make_shared<ColumnDynamic>();
        sliced->data_ = data_->Slice(begin, len)->AsStrict<ColumnString>();
        return sliced;
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnDynamic>(); }
    void Swap(Column& other) override {
        auto& col = dynamic_cast<ColumnDynamic&>(other);
        data_.swap(col.data_);
    }

    ItemView GetItem(size_t index) const override { return data_->GetItem(index); }

private:
    std::shared_ptr<ColumnString> data_;
};
}  // namespace clickhouse
