#pragma once

#include <QString>
#include <utility>
#include <variant>

namespace pdfstudio {

struct Error {
    QString code;
    QString message;

    static Error make(QString code, QString message) {
        return Error{std::move(code), std::move(message)};
    }
};

template <typename T>
class Result {
public:
    Result() : m_data(Error{}) {}
    static Result ok(T value) { return Result(std::move(value)); }
    static Result err(Error error) { return Result(std::move(error)); }
    static Result err(QString code, QString message) {
        return Result(Error::make(std::move(code), std::move(message)));
    }

    [[nodiscard]] bool isOk() const noexcept { return std::holds_alternative<T>(m_data); }
    [[nodiscard]] bool isErr() const noexcept { return !isOk(); }
    [[nodiscard]] explicit operator bool() const noexcept { return isOk(); }

    [[nodiscard]] T& value() & { return std::get<T>(m_data); }
    [[nodiscard]] const T& value() const& { return std::get<T>(m_data); }
    [[nodiscard]] T&& value() && { return std::get<T>(std::move(m_data)); }

    [[nodiscard]] const Error& error() const& { return std::get<Error>(m_data); }

private:
    explicit Result(T value) : m_data(std::move(value)) {}
    explicit Result(Error error) : m_data(std::move(error)) {}
    std::variant<T, Error> m_data;
};

template <>
class Result<void> {
public:
    static Result ok() { return Result(true, {}); }
    static Result err(Error error) { return Result(false, std::move(error)); }
    static Result err(QString code, QString message) {
        return Result(false, Error::make(std::move(code), std::move(message)));
    }

    [[nodiscard]] bool isOk() const noexcept { return m_ok; }
    [[nodiscard]] bool isErr() const noexcept { return !m_ok; }
    [[nodiscard]] explicit operator bool() const noexcept { return m_ok; }
    [[nodiscard]] const Error& error() const& { return m_error; }

private:
    Result(bool ok, Error error) : m_ok(ok), m_error(std::move(error)) {}
    bool m_ok = false;
    Error m_error;
};

} // namespace pdfstudio
