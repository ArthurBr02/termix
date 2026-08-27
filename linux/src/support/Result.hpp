#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace termix {

/// Interrompt le programme sur une violation de précondition.
///
/// Équivalent du piège de Swift : lire la valeur d'un `Result` en erreur est un bug d'appelant, pas
/// un cas d'exécution. Volontairement actif en Release aussi — un `assert` compilé hors du binaire
/// rendrait la faute silencieuse et la lecture indéterminée.
[[noreturn]] void abortOnMisuse(std::string_view reason);

/// Enveloppe l'erreur, pour que `Result<T, E>` reste sans ambiguïté quand `T` et `E` coïncident.
template <typename E>
struct Failure {
    E error;
};

template <typename E>
[[nodiscard]] auto fail(E&& error) -> Failure<std::decay_t<E>> {
    return Failure<std::decay_t<E>>{std::forward<E>(error)};
}

/// Une valeur, ou l'erreur qui explique son absence.
///
/// Remplace le `throws` typé de Swift. `std::expected` ferait l'affaire mais n'arrive qu'en C++23,
/// hors de portée des distributions visées.
template <typename T, typename E>
class Result {
public:
    using ValueType = T;
    using ErrorType = E;

    Result(T value) : storage_(Held{std::move(value)}) {}       // NOLINT(*-explicit-constructor)
    Result(Failure<E> failure) : storage_(std::move(failure)) {} // NOLINT(*-explicit-constructor)

    [[nodiscard]] bool ok() const noexcept { return std::holds_alternative<Held>(storage_); }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] const T& value() const {
        if (!ok()) abortOnMisuse("value() sur un Result en erreur");
        return std::get<Held>(storage_).value;
    }

    [[nodiscard]] T& value() {
        if (!ok()) abortOnMisuse("value() sur un Result en erreur");
        return std::get<Held>(storage_).value;
    }

    [[nodiscard]] const E& error() const {
        if (ok()) abortOnMisuse("error() sur un Result valide");
        return std::get<Failure<E>>(storage_).error;
    }

    /// La valeur, ou le repli. Ne consulte jamais l'erreur — c'est la voie sûre.
    [[nodiscard]] T valueOr(T fallback) const {
        return ok() ? std::get<Held>(storage_).value : std::move(fallback);
    }

    /// Le message de l'erreur, présentable à l'utilisateur. Vide si le résultat est valide.
    [[nodiscard]] std::string message() const {
        return ok() ? std::string{} : std::get<Failure<E>>(storage_).error.message();
    }

private:
    struct Held {
        T value;
    };

    std::variant<Held, Failure<E>> storage_;
};

/// Une opération qui réussit ou échoue, sans rien rendre. Pendant de `throws` sur une fonction
/// Swift sans valeur de retour.
template <typename E>
class Result<void, E> {
public:
    using ValueType = void;
    using ErrorType = E;

    Result() = default;
    Result(Failure<E> failure) : failure_(std::move(failure)) {} // NOLINT(*-explicit-constructor)

    [[nodiscard]] static Result success() { return Result{}; }

    [[nodiscard]] bool ok() const noexcept { return !failure_.has_value(); }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] const E& error() const {
        if (ok()) abortOnMisuse("error() sur un Result valide");
        return failure_->error;
    }

    [[nodiscard]] std::string message() const {
        return ok() ? std::string{} : failure_->error.message();
    }

private:
    std::optional<Failure<E>> failure_;
};

}  // namespace termix
