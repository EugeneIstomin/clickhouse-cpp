#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

#include "clickhouse/base/socket.h"
#include "clickhouse/base/wire_format.h"
#include "clickhouse/columns/column.h"
#include "clickhouse/columns/nullable.h"
#include "clickhouse/columns/numeric.h"
#include "clickhouse/columns/string.h"
#include "clickhouse/types/types.h"

namespace clickhouse {

struct MemberAccessor {
    const uint8_t* base{nullptr};
    size_t stride{0};
    size_t offset{0};

    template <typename M>
    inline const M& at(size_t index) const {
        return *reinterpret_cast<const M*>(base + offset + stride * index);
    }
};

template <typename DTO, typename Member>
inline MemberAccessor MakeAccessor(const DTO* rows, const Member& first_member_ref) {
    const auto base = reinterpret_cast<const uint8_t*>(&rows[0]);
    const auto ref0 = reinterpret_cast<const uint8_t*>(&first_member_ref);
    MemberAccessor acc;
    acc.base   = base;
    acc.stride = sizeof(DTO);
    acc.offset = static_cast<size_t>(ref0 - base);
    return acc;
}

// Numeric view column (int/uint/float/double)
template <typename M>
class ColumnNumericView : public Column {
public:
    ColumnNumericView(TypeRef type, MemberAccessor access, size_t size) : Column(type), access_(access), size_(size) {}

    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < size_; ++i) {
            const auto& v = access_.template at<M>(i);
            WireFormat::WriteBytes(*output, &v, sizeof(M));
        }
    }
    void Clear() override {}
    size_t Size() const override { return size_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > size_) begin = size_;
        len              = std::min(len, size_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnNumericView<M>>(type_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnNumericView<M>>(type_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnNumericView<M>&>(other);
        std::swap(access_, o.access_);
        std::swap(size_, o.size_);
    }

private:
    MemberAccessor access_;
    size_t size_;
};

// String view column (std::string or std::string_view member)
template <typename StringLike>
class ColumnStringView : public Column {
public:
    ColumnStringView(MemberAccessor access, size_t size) : Column(Type::CreateString()), access_(access), size_(size) {}
    ColumnStringView(TypeRef type, MemberAccessor access, size_t size) : Column(type), access_(access), size_(size) {}

    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < size_; ++i) {
            const auto& v = access_.template at<StringLike>(i);
            if constexpr (std::is_same_v<StringLike, std::string_view>) {
                WireFormat::WriteString(*output, v);
            } else {
                WireFormat::WriteString(*output, std::string_view(v.data(), v.size()));
            }
        }
    }
    void Clear() override {}
    size_t Size() const override { return size_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > size_) begin = size_;
        len              = std::min(len, size_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnStringView<StringLike>>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnStringView<StringLike>>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnStringView<StringLike>&>(other);
        std::swap(access_, o.access_);
        std::swap(size_, o.size_);
    }

private:
    MemberAccessor access_;
    size_t size_;
};

// Nullable view for std::optional<M> members
template <typename M>
class ColumnNullableView : public Column {
public:
    using Opt = std::optional<M>;

    ColumnNullableView(TypeRef nested_type, MemberAccessor access, size_t size)
        : Column(Type::CreateNullable(nested_type)), access_(access), size_(size), nested_type_(nested_type) {}

    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        // write nulls
        for (size_t i = 0; i < size_; ++i) {
            const auto& v        = access_.template at<Opt>(i);
            const uint8_t isnull = v.has_value() ? 0 : 1;
            WireFormat::WriteBytes(*output, &isnull, sizeof(uint8_t));
        }
        // write nested values (default constructed for nulls)
        for (size_t i = 0; i < size_; ++i) {
            const auto& v = access_.template at<Opt>(i);
            const M out   = v.has_value() ? *v : M{};
            if constexpr (std::is_same_v<M, std::string> || std::is_same_v<M, std::string_view>) {
                if constexpr (std::is_same_v<M, std::string_view>)
                    WireFormat::WriteString(*output, out);
                else
                    WireFormat::WriteString(*output, std::string_view(out.data(), out.size()));
            } else {
                WireFormat::WriteBytes(*output, &out, sizeof(M));
            }
        }
    }
    void Clear() override {}
    size_t Size() const override { return size_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > size_) begin = size_;
        len              = std::min(len, size_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnNullableView<M>>(nested_type_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnNullableView<M>>(nested_type_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnNullableView<M>&>(other);
        std::swap(access_, o.access_);
        std::swap(size_, o.size_);
    }

private:
    MemberAccessor access_;
    size_t size_;
    TypeRef nested_type_;
};

// FixedString(N) view
template <typename StringLike>
class ColumnFixedStringView : public Column {
public:
    ColumnFixedStringView(size_t fixed_size, MemberAccessor access, size_t rows)
        : Column(Type::CreateString(fixed_size)), fixed_size_(fixed_size), access_(access), rows_(rows) {}

    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        static const char zeros[256] = {0};
        for (size_t i = 0; i < rows_; ++i) {
            const auto& v = access_.template at<StringLike>(i);
            size_t sz;
            const char* data_ptr;
            if constexpr (std::is_same_v<StringLike, std::string_view>) {
                sz       = v.size();
                data_ptr = v.data();
            } else {
                sz       = v.size();
                data_ptr = v.data();
            }
            if (sz > fixed_size_) throw ValidationError("FixedString overflow");
            WireFormat::WriteBytes(*output, data_ptr, sz);
            size_t pad = fixed_size_ - sz;
            while (pad) {
                const size_t chunk = std::min(pad, sizeof(zeros));
                WireFormat::WriteBytes(*output, zeros, chunk);
                pad -= chunk;
            }
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnFixedStringView<StringLike>>(fixed_size_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnFixedStringView<StringLike>>(fixed_size_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnFixedStringView<StringLike>&>(other);
        std::swap(fixed_size_, o.fixed_size_);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    size_t fixed_size_;
    MemberAccessor access_;
    size_t rows_;
};

// Date view (writes uint16 days since epoch)
class ColumnDateView : public Column {
public:
    ColumnDateView(MemberAccessor access, size_t rows) : Column(Type::CreateDate()), access_(access), rows_(rows) {}

    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            const auto& t = access_.template at<std::time_t>(i);
            uint16_t days = static_cast<uint16_t>(t / 86400);
            WireFormat::WriteBytes(*output, &days, sizeof(days));
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnDateView>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnDateView>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnDateView&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// Date32 view (writes int32 days since epoch)
class ColumnDate32View : public Column {
public:
    ColumnDate32View(MemberAccessor access, size_t rows) : Column(Type::CreateDate32()), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            const auto& t = access_.template at<std::time_t>(i);
            int32_t days  = static_cast<int32_t>(t / 86400);
            WireFormat::WriteBytes(*output, &days, sizeof(days));
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnDate32View>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnDate32View>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnDate32View&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// DateTime view (writes uint32 seconds since epoch)
class ColumnDateTimeView : public Column {
public:
    ColumnDateTimeView(MemberAccessor access, size_t rows, std::string timezone = {})
        : Column(Type::CreateDateTime(std::move(timezone))), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            const auto& t = access_.template at<std::time_t>(i);
            uint32_t sec  = static_cast<uint32_t>(t);
            WireFormat::WriteBytes(*output, &sec, sizeof(sec));
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnDateTimeView>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnDateTimeView>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnDateTimeView&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// DateTime64 view (writes Int64 value representing time in 10^precision ticks)
class ColumnDateTime64View : public Column {
public:
    ColumnDateTime64View(size_t precision, MemberAccessor access, size_t rows, std::string timezone = {})
        : Column(Type::CreateDateTime64(precision, std::move(timezone))), precision_(precision), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            const auto& v = access_.template at<Int64>(i);
            WireFormat::WriteBytes(*output, &v, sizeof(v));
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnDateTime64View>(precision_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnDateTime64View>(precision_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnDateTime64View&>(other);
        std::swap(precision_, o.precision_);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    size_t precision_;
    MemberAccessor access_;
    size_t rows_;
};

// UUID view (pair<uint64_t, uint64_t>)
class ColumnUUIDView : public Column {
public:
    ColumnUUIDView(MemberAccessor access, size_t rows) : Column(Type::CreateUUID()), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            const auto& p = access_.template at<UUID>(i);
            WireFormat::WriteBytes(*output, &p.first, sizeof(p.first));
            WireFormat::WriteBytes(*output, &p.second, sizeof(p.second));
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnUUIDView>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnUUIDView>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnUUIDView&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// Enum view (Enum8/Enum16) writes underlying value but keeps type via metadata.
// Member type can be an enum or the underlying arithmetic type itself.
template <typename Member, typename Underlying = Member>
class ColumnEnumView : public Column {
public:
    ColumnEnumView(TypeRef enum_type, MemberAccessor access, size_t rows) : Column(enum_type), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            if constexpr (std::is_enum_v<Member>) {
                const auto e       = access_.template at<Member>(i);
                const Underlying v = static_cast<Underlying>(e);
                WireFormat::WriteBytes(*output, &v, sizeof(Underlying));
            } else {
                const auto v = access_.template at<Member>(i);
                WireFormat::WriteBytes(*output, &v, sizeof(Underlying));
            }
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnEnumView<Underlying>>(type_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnEnumView<Underlying>>(type_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnEnumView<Member, Underlying>&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// Tuple view composing sub-columns
class ColumnTupleView : public Column {
public:
    ColumnTupleView(std::vector<ColumnRef> children) : Column(Type::CreateTuple(CollectTypes(children))), children_(std::move(children)) {}

    void Append(ColumnRef) override {}
    void Reserve(size_t new_cap) override {
        for (auto& c : children_) c->Reserve(new_cap);
    }
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SavePrefix(OutputStream* out) override {
        for (auto& c : children_) c->SavePrefix(out);
    }
    void SaveBody(OutputStream* out) override {
        for (auto& c : children_) c->SaveBody(out);
    }
    void Clear() override { children_.clear(); }
    size_t Size() const override { return children_.empty() ? 0 : children_[0]->Size(); }
    ColumnRef Slice(size_t begin, size_t len) const override {
        std::vector<ColumnRef> parts;
        parts.reserve(children_.size());
        for (auto& c : children_) parts.push_back(c->Slice(begin, len));
        return std::make_shared<ColumnTupleView>(std::move(parts));
    }
    ColumnRef CloneEmpty() const override {
        std::vector<ColumnRef> empty;
        empty.reserve(children_.size());
        for (auto& c : children_) empty.push_back(c->CloneEmpty());
        return std::make_shared<ColumnTupleView>(std::move(empty));
    }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnTupleView&>(other);
        children_.swap(o.children_);
    }

private:
    static std::vector<TypeRef> CollectTypes(const std::vector<ColumnRef>& cols) {
        std::vector<TypeRef> res;
        res.reserve(cols.size());
        for (const auto& c : cols) res.push_back(c->Type());
        return res;
    }
    std::vector<ColumnRef> children_;
};

// IPv4 view
template <typename Member>
class ColumnIPv4View : public Column {
public:
    ColumnIPv4View(MemberAccessor access, size_t rows) : Column(Type::CreateIPv4()), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            uint32_t out;
            if constexpr (std::is_same_v<Member, in_addr>) {
                const auto& ip = access_.template at<in_addr>(i);
                out            = htonl(ip.s_addr);
            } else {
                const auto& v = access_.template at<uint32_t>(i);
                out           = v;
            }
            WireFormat::WriteBytes(*output, &out, sizeof(out));
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnIPv4View<Member>>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnIPv4View<Member>>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnIPv4View<Member>&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// IPv6 view (in6_addr)
class ColumnIPv6View : public Column {
public:
    ColumnIPv6View(MemberAccessor access, size_t rows) : Column(Type::CreateIPv6()), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        for (size_t i = 0; i < rows_; ++i) {
            const auto& ip = access_.template at<in6_addr>(i);
            WireFormat::WriteBytes(*output, ip.s6_addr, 16);
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnIPv6View>(a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnIPv6View>(access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnIPv6View&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
};

// Array view for std::vector<Elem>
template <typename Container, typename Elem>
class ColumnArrayView : public Column {
public:
    ColumnArrayView(TypeRef nested_type, MemberAccessor access, size_t rows)
        : Column(Type::CreateArray(nested_type)), access_(access), rows_(rows), nested_type_(nested_type) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        uint64_t running = 0;
        for (size_t i = 0; i < rows_; ++i) {
            const auto& cont = access_.template at<Container>(i);
            running += static_cast<uint64_t>(cont.size());
            WireFormat::WriteBytes(*output, &running, sizeof(running));
        }
        for (size_t i = 0; i < rows_; ++i) {
            const auto& cont = access_.template at<Container>(i);
            if constexpr (std::is_same_v<Elem, std::string> || std::is_same_v<Elem, std::string_view>) {
                for (const auto& v : cont) {
                    if constexpr (std::is_same_v<Elem, std::string_view>)
                        WireFormat::WriteString(*output, v);
                    else
                        WireFormat::WriteString(*output, std::string_view(v.data(), v.size()));
                }
            } else {
                for (const auto& v : cont) {
                    WireFormat::WriteBytes(*output, &v, sizeof(Elem));
                }
            }
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnArrayView<Container, Elem>>(nested_type_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnArrayView<Container, Elem>>(nested_type_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnArrayView<Container, Elem>&>(other);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    MemberAccessor access_;
    size_t rows_;
    TypeRef nested_type_;
};

// Map view for containers of std::pair<K,V>
template <typename Container, typename K, typename V>
class ColumnMapView : public Column {
public:
    ColumnMapView(TypeRef key_type, TypeRef value_type, MemberAccessor access, size_t rows)
        : Column(Type::CreateMap(key_type, value_type)), key_type_(key_type), value_type_(value_type), access_(access), rows_(rows) {}
    void Append(ColumnRef) override {}
    void Reserve(size_t) override {}
    bool LoadBody(InputStream*, size_t) override { return false; }
    void SaveBody(OutputStream* output) override {
        uint64_t running = 0;
        for (size_t i = 0; i < rows_; ++i) {
            const auto& cont = access_.template at<Container>(i);
            running += static_cast<uint64_t>(cont.size());
            WireFormat::WriteBytes(*output, &running, sizeof(running));
        }
        // Write keys
        for (size_t i = 0; i < rows_; ++i) {
            const auto& cont = access_.template at<Container>(i);
            for (const auto& kv : cont) {
                if constexpr (std::is_same_v<K, std::string> || std::is_same_v<K, std::string_view>) {
                    if constexpr (std::is_same_v<K, std::string_view>)
                        WireFormat::WriteString(*output, kv.first);
                    else
                        WireFormat::WriteString(*output, std::string_view(kv.first.data(), kv.first.size()));
                } else {
                    WireFormat::WriteBytes(*output, &kv.first, sizeof(K));
                }
            }
        }
        // Write values
        for (size_t i = 0; i < rows_; ++i) {
            const auto& cont = access_.template at<Container>(i);
            for (const auto& kv : cont) {
                if constexpr (std::is_same_v<V, std::string> || std::is_same_v<V, std::string_view>) {
                    if constexpr (std::is_same_v<V, std::string_view>)
                        WireFormat::WriteString(*output, kv.second);
                    else
                        WireFormat::WriteString(*output, std::string_view(kv.second.data(), kv.second.size()));
                } else {
                    WireFormat::WriteBytes(*output, &kv.second, sizeof(V));
                }
            }
        }
    }
    void Clear() override {}
    size_t Size() const override { return rows_; }
    ColumnRef Slice(size_t begin, size_t len) const override {
        if (begin > rows_) begin = rows_;
        len              = std::min(len, rows_ - begin);
        MemberAccessor a = access_;
        a.base += a.stride * begin;
        return std::make_shared<ColumnMapView<Container, K, V>>(key_type_, value_type_, a, len);
    }
    ColumnRef CloneEmpty() const override { return std::make_shared<ColumnMapView<Container, K, V>>(key_type_, value_type_, access_, 0); }
    void Swap(Column& other) override {
        auto& o = dynamic_cast<ColumnMapView<Container, K, V>&>(other);
        std::swap(key_type_, o.key_type_);
        std::swap(value_type_, o.value_type_);
        std::swap(access_, o.access_);
        std::swap(rows_, o.rows_);
    }

private:
    TypeRef key_type_;
    TypeRef value_type_;
    MemberAccessor access_;
    size_t rows_;
};

}  // namespace clickhouse
