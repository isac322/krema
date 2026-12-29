// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <memory>
#include <new>
#include <utility>

namespace krema
{

template<typename T>
struct RoomyDelete {
    void operator()(T *object) const
    {
        std::destroy_at(object);
        ::operator delete(object);
    }
};

template<typename T>
using RoomyPtr = std::unique_ptr<T, RoomyDelete<T>>;

/// Creates an object of KWin with free memory behind it. The effect also runs in
/// later patch releases than the one it was built for, and those can append
/// members to a class: 6.6.7 did so to GLFramebuffer.
template<typename T, typename... Args>
RoomyPtr<T> makeRoomy(Args &&...args)
{
    static_assert(alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__);
    constexpr std::size_t room = 256;
    return RoomyPtr<T>(new (::operator new(sizeof(T) + room)) T(std::forward<Args>(args)...));
}

} // namespace krema
