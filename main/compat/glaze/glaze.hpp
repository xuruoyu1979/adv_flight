// Minimal stand-in for the parts of glaze used by kys-cpp's NewSave.h.
// It implements just enough compile-time reflection helpers (object, meta,
// for_each, get, get_member) so glz::meta specializations keep working
// without pulling the full glaze library onto the microcontroller.
#pragma once

#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

namespace glz
{
    template <class T>
    struct meta;
    using std::tuple_size_v;

    template <class... Args>
    struct Object
    {
        std::tuple<Args...> value;
        constexpr explicit Object(Args... args) : value(std::move(args)...) {}
    };

    template <class... Args>
    constexpr Object<Args...> object(Args... args)
    {
        return Object<Args...>(std::move(args)...);
    }

    template <size_t I, class T>
    constexpr decltype(auto) get(T&& obj)
    {
        if constexpr (requires { std::get<I>(std::forward<T>(obj).value); })
            return std::get<I>(std::forward<T>(obj).value);
        else
            return std::get<I>(std::forward<T>(obj));
    }

    template <size_t I, class T>
    constexpr auto& get_member(T& obj, std::tuple<> const&)
    {
        return obj;
    }

    template <class T, class F>
    constexpr decltype(auto) get_member(T& obj, F&& fn)
    {
        if constexpr (std::is_member_pointer_v<std::remove_cvref_t<F>>)
            return obj.*fn;
        else
            return fn(obj);
    }

    template <size_t N, class F, size_t... I>
    constexpr void for_each_impl(F&& f, std::index_sequence<I...>)
    {
        (f.template operator()<I>(), ...);
    }

    template <size_t N, class F>
    constexpr void for_each(F&& f)
    {
        for_each_impl<N>(std::forward<F>(f), std::make_index_sequence<N>{});
    }

    namespace detail
    {
        template <class T>
        struct ObjectOf;
        template <class... A>
        struct ObjectOf<Object<A...>>
        {
            using type = Object<A...>;
        };
    }

    template <class T>
    struct ValueOf
    {
        using type = typename detail::ObjectOf<std::remove_cvref_t<decltype(meta<T>::value)>>::type;
    };
}
