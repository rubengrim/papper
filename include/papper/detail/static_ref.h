#pragma once

#include "papper/codec.h"

namespace papper::detail
{

// Data with a static lifetime can be wrapped by StaticDataRef to be encoded
// into the queue by just copying a pointer to the data, instead of encoding
// the actual data
template <typename T>
class StaticDataRef
{
  public:
    StaticDataRef() : data_ptr{ nullptr } {};

    explicit StaticDataRef(T* data) : data_ptr{ data } {}

    explicit StaticDataRef(const std::string& str) : data_ptr{ str.c_str() } {}

    explicit StaticDataRef(std::string_view str) : data_ptr{ str.data() } {}

    T* get() const
    {
        return data_ptr;
    }

  private:
    T* data_ptr;
};

StaticDataRef(const std::string& str) -> StaticDataRef<const char>;
StaticDataRef(std::string_view str) -> StaticDataRef<const char>;

}

namespace papper
{

template <typename T>
struct Codec<detail::StaticDataRef<T> >
{
    // Always decoded into a pointer to the type the reference holds
    using DecodedT = T*;

    static size_t encoded_size(const detail::StaticDataRef<T>&)
    {
        return sizeof(T*);
    }

    static void encode(std::byte*& buffer,
                       const detail::StaticDataRef<T>& value, const size_t)
    {
        T* ptr = value.get();
        std::memcpy(buffer, &ptr, sizeof(T*));
        buffer += sizeof(T*);
    }

    static void decode(const std::byte*& buffer, DecodedT& value)
    {
        std::memcpy(&value, buffer, sizeof(T*));
        buffer += sizeof(T*);
    }
};

}
