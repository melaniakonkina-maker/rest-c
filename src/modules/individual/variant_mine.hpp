#pragma once
// Калькулятор дивидендной политики компании.
// Пример: прибыль 1000000, акций 10000, доли [0.5, 0.3, 0.2], ставка 0.13.
// На акцию приходится 100, выплаты 500000, 300000, 200000, НДФЛ 130000.

#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include "../../json.hpp"

namespace TaskVariant {
    constexpr double MAX_VALUE = 1e12;

    struct Input {
        double net_profit = 0;
        double share_count = 0;
        std::vector<double> fractions;
        double tax_rate = 0;
        std::string parse_error;
    };

    struct Output {
        double dividend = 0;
        std::vector<double> payments;
        double total_tax = 0;
    };

    // Читаем только нужные типы JSON: объект с числами и массивом чисел.
    namespace detail {
        inline void skip_spaces(std::string_view& s) {
            auto pos = s.find_first_not_of(" \t\r\n");
            s.remove_prefix(pos == s.npos ? s.size() : pos);
        }

        inline bool take(std::string_view& s, char c) {
            skip_spaces(s);
            if (s.empty() || s.front() != c) return false;
            s.remove_prefix(1);
            return true;
        }

        // Имена полей могут приходить в UTF-8 или в записи JSON \uXXXX.
        inline bool read_key(std::string_view& s, std::string& key) {
            if (!take(s, '"')) return false;
            while (!s.empty() && s.front() != '"') {
                if (s.front() != '\\') {
                    key += s.front();
                    s.remove_prefix(1);
                    continue;
                }
                if (s.size() < 6 || s[1] != 'u') return false;
                unsigned code = 0;
                auto end = s.data() + 6;
                auto r = std::from_chars(s.data() + 2, end, code, 16);
                if (r.ptr != end || code > 0x7ff) return false;
                if (code < 128) key += char(code);
                else {
                    key += char(0xc0 | (code >> 6));
                    key += char(0x80 | (code & 63));
                }
                s.remove_prefix(6);
            }
            return take(s, '"') && take(s, ':');
        }

        inline bool number(std::string_view& s, double& value) {
            skip_spaces(s);
            // JSON не допускает ведущие нули, .5 и 1. без дробной части.
            auto digits = s.substr(!s.empty() && s.front() == '-' ? 1 : 0);
            if (digits.empty() || digits.front() < '0' || digits.front() > '9') return false;
            if (digits[0] == '0' && digits.size() > 1 &&
                digits[1] >= '0' && digits[1] <= '9') return false;

            auto r = std::from_chars(s.data(), s.data() + s.size(), value);
            if (r.ec != std::errc{} || !std::isfinite(value)) return false;
            auto token = s.substr(0, r.ptr - s.data());
            auto dot = token.find('.');
            if (dot != token.npos && (dot + 1 == token.size() ||
                token[dot + 1] < '0' || token[dot + 1] > '9')) return false;
            s.remove_prefix(token.size());
            return true;
        }

        inline bool array(std::string_view& s, std::vector<double>& values) {
            if (!take(s, '[')) return false;
            if (take(s, ']')) return true;
            do {
                double x;
                if (!number(s, x)) return false;
                values.push_back(x);
            } while (take(s, ','));
            return take(s, ']');
        }
    }

    inline Input parse(std::string_view body) {
        Input in;
        in.parse_error = "Некорректный JSON";
        if (!detail::take(body, '{')) return in;

        bool profit = false, count = false, fractions = false, rate = false;
        if (!detail::take(body, '}')) {
            do {
                std::string key;
                if (!detail::read_key(body, key)) return in;
                bool ok;
                if (key == "чистая_прибыль" && !profit)
                    ok = profit = detail::number(body, in.net_profit);
                else if (key == "количество_акций" && !count)
                    ok = count = detail::number(body, in.share_count);
                else if (key == "доли_акционеров" && !fractions)
                    ok = fractions = detail::array(body, in.fractions);
                else if (key == "ставка_ндфл" && !rate)
                    ok = rate = detail::number(body, in.tax_rate);
                else {
                    in.parse_error = "Неизвестное или повторяющееся поле";
                    return in;
                }
                if (!ok) {
                    in.parse_error = "Некорректное значение поля " + key;
                    return in;
                }
            } while (detail::take(body, ','));
            if (!detail::take(body, '}')) return in;
        }
        detail::skip_spaces(body);
        if (!body.empty()) return in;
        if (!profit) in.parse_error = "Нет поля чистая_прибыль";
        else if (!count) in.parse_error = "Нет поля количество_акций";
        else if (!fractions) in.parse_error = "Нет поля доли_акционеров";
        else if (!rate) in.parse_error = "Нет поля ставка_ндфл";
        else in.parse_error.clear();
        return in;
    }

    inline std::string validate(const Input& in) {
        if (!in.parse_error.empty()) return in.parse_error;
        if (!(in.net_profit >= 0 && in.net_profit <= MAX_VALUE))
            return "Чистая прибыль должна быть от 0 до 10^12";
        if (!(in.share_count >= 1 && in.share_count <= MAX_VALUE))
            return "Количество акций должно быть от 1 до 10^12";
        if (!(in.tax_rate >= 0 && in.tax_rate <= 1))
            return "Ставка НДФЛ должна быть от 0 до 1";
        if (in.fractions.empty()) return "Укажите хотя бы одну долю";

        double sum = 0;
        for (double fraction : in.fractions) {
            if (!(fraction >= 0 && fraction <= 1))
                return "Каждая доля должна быть от 0 до 1";
            sum += fraction;
        }
        // Учитываем погрешность сложения десятичных дробей.
        if (std::abs(sum - 1) > 1e-12) return "Сумма долей должна равняться 1";
        return "";
    }

    inline Output calculate(const Input& in) {
        Output out;
        out.dividend = in.net_profit / in.share_count;
        for (double fraction : in.fractions) {
            // Дивиденд × количество акций = прибыль. Не округляем промежуточные суммы.
            double payment = in.net_profit * fraction;
            out.payments.push_back(payment);
            out.total_tax += payment * in.tax_rate;
        }
        return out;
    }

    // Округляем только при выводе. Целые суммы выводим без ".00".
    inline std::string money(double value) {
        std::ostringstream s;
        s << std::fixed << std::setprecision(2) << std::abs(value);
        auto text = s.str();
        while (text.back() == '0') text.pop_back();
        if (text.back() == '.') text.pop_back();
        return text;
    }

    inline std::string to_json(const Output& out) {
        std::string payments;
        for (double payment : out.payments) {
            if (!payments.empty()) payments += ", ";
            payments += money(payment);
        }
        JObj result;
        result.str("дивиденд_на_акцию", "Дивиденд на акцию: " + money(out.dividend));
        result.str("суммы_выплат", "Выплаты: " + payments);
        result.str("сумма_ндфл", "НДФЛ: " + money(out.total_tax));
        return result.str();
    }
}
