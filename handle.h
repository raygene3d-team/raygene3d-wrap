/*================================================================================
RayGene3D Framework
--------------------------------------------------------------------------------
RayGene3D is licensed under MIT License
================================================================================
The MIT License
--------------------------------------------------------------------------------
Copyright (c) 2021

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
================================================================================*/


#pragma once

#include <memory>
#include <type_traits>
#include <utility>

namespace RayGene3D
{
  // Specialize for a native pointer type. Create(context, args..., out) transfers
  // one handle on success. Succeeded(result) and Destroy(context, handle) must
  // not throw. A borrowed context must outlive every handle it releases.
  template<typename T>
  struct HandleTraits;

  template<typename T, typename Traits = HandleTraits<T>>
  struct DestroyHandle
  {
    using pointer = T;
    using Context = typename Traits::Context;

    [[no_unique_address]] Context context{};

    void operator()(T handle) const noexcept
    {
      Traits::Destroy(context, handle);
    }
  };

  template<typename T, typename Traits>
  using UniqueHandleWithTraits = std::unique_ptr<std::remove_pointer_t<T>, DestroyHandle<T, Traits>>;

  namespace detail
  {
    template<typename T, auto DestroyFn>
    struct StatelessHandleTraits
    {
      struct Context {};
      static void Destroy(Context, T handle) noexcept { DestroyFn(handle); }
    };
  }

  // A single-argument destroy function needs no per-handle context.
  // Without one, use the native handle's creation and destruction traits.
  template<typename T, auto DestroyFn = nullptr>
  using UniqueHandle = UniqueHandleWithTraits<T, std::conditional_t<
    std::is_same_v<decltype(DestroyFn), std::nullptr_t>,
    HandleTraits<T>, detail::StatelessHandleTraits<T, DestroyFn>>>;

  template<typename T>
  using SharedHandle = std::shared_ptr<std::remove_pointer_t<T>>;

  template<typename T, typename Traits, typename... Args>
  auto CreateHandle(UniqueHandleWithTraits<T, Traits>& owner, typename Traits::Context context, Args&&... args)
  {
    using Deleter = DestroyHandle<T, Traits>;
    static_assert(std::is_nothrow_move_constructible_v<Deleter>);
    static_assert(std::is_nothrow_move_assignable_v<Deleter>);

    // Failed native calls may leave the output unspecified. Only read it on success.
    T handle{};
    const auto result = Traits::Create(context, std::forward<Args>(args)..., &handle);
    if (Traits::Succeeded(result))
      owner = UniqueHandleWithTraits<T, Traits>(handle, Deleter{ std::move(context) });

    return result;
  }

  // shared_ptr erases the deleter type. Acquire uniquely first so the handle
  // stays protected even if allocating the shared control block fails.
  template<typename U, typename Traits = HandleTraits<U*>, typename... Args>
  auto CreateHandle(std::shared_ptr<U>& owner, typename Traits::Context context, Args&&... args)
  {
    UniqueHandleWithTraits<U*, Traits> temporary;
    const auto result = CreateHandle(temporary, std::move(context), std::forward<Args>(args)...);
    if (Traits::Succeeded(result))
      owner = std::move(temporary);

    return result;
  }
}
