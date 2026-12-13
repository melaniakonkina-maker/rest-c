#pragma once
// ============================================================================
// МОДУЛЬ INDIVIDUAL: расчёт, история и автотесты.
// Не содержит математики — только вызовы функций варианта.
// ============================================================================

#include <algorithm>
#include <string>
#include "../../lib/httplib.h"
#include "../../database.hpp"
#include "../../json.hpp"
#include "../../routes/auth.hpp"

#include "variant_mine.hpp"

namespace Individual {
    using namespace std;
    using namespace httplib;

    struct TestCase {
        string group;
        string name;
        bool ok;
    };

    // Проверяем весь путь от JSON до результата без записи тестовых данных в БД.
    inline vector<TestCase> run_variant_tests() {
        using namespace TaskVariant;
        vector<TestCase> tests;
        auto request = [](string profit, string count, string fractions, string rate) {
            return "{\"чистая_прибыль\":" + profit + ",\"количество_акций\":" + count +
                   ",\"доли_акционеров\":" + fractions + ",\"ставка_ндфл\":" + rate + "}";
        };
        auto valid = [&](string name, string body, string dividend, string payments, string tax) {
            auto in = parse(body);
            JObj expected;
            expected.str("дивиденд_на_акцию", "Дивиденд на акцию: " + dividend);
            expected.str("суммы_выплат", "Выплаты: " + payments);
            expected.str("сумма_ндфл", "НДФЛ: " + tax);
            bool ok = validate(in).empty() && to_json(calculate(in)) == expected.str();
            tests.push_back({"Расчёт", name, ok});
        };
        auto invalid = [&](string name, string body) {
            tests.push_back({"Валидация", name, !validate(parse(body)).empty()});
        };

        valid("Контрольный пример", request("1000000","10000","[0.5,0.3,0.2]","0.13"),
              "100", "500000, 300000, 200000", "130000");
        valid("Нулевая прибыль", request("0","1","[1]","0.13"), "0", "0", "0");
        valid("Верхние границы", request("1e12","1e12","[1]","1"),
              "1", "1000000000000", "1000000000000");
        valid("Нулевая ставка и доля", request("50","1","[0,1]","0"), "50", "0, 50", "0");
        valid("Дробный дивиденд", request("100","3","[0.25,0.75]","0.13"), "33.33", "25, 75", "13");

        invalid("Убыток", request("-1","1","[1]","0"));
        invalid("Превышен предел прибыли", request("1000000000001","1","[1]","0"));
        invalid("Нет акций", request("1","0","[1]","0"));
        invalid("Превышен предел акций", request("1","1000000000001","[1]","0"));
        invalid("Отрицательная ставка", request("1","1","[1]","-0.01"));
        invalid("Ставка выше 1", request("1","1","[1]","1.01"));
        invalid("Пустой массив", request("1","1","[]","0"));
        invalid("Отрицательная доля", request("1","1","[-0.1,0.6,0.5]","0"));
        invalid("Сумма меньше 1", request("1","1","[0.4,0.3,0.2]","0"));
        invalid("Сумма больше 1", request("1","1","[0.7,0.4]","0"));
        invalid("Количество вместо долей", request("1","10000","[5000,3000,2000]","0"));
        invalid("Строка вместо числа", request("\"1\"","1","[1]","0"));
        invalid("Нечисловая доля", request("1","1","[null]","0"));
        invalid("Нет ставки", R"({"чистая_прибыль":1,"количество_акций":1,"доли_акционеров":[1]})");
        invalid("Лишняя запятая", request("1","1","[1,]","0"));
        return tests;
    }

    inline void init_routes(Server& svr) {

        // ─── POST /works/calc-individual ────────────────────────────────────
        svr.Post("/api/v1.1/works/calc-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { res.status = 401; return; }

            auto in = TaskVariant::parse(req.body);

            string err = TaskVariant::validate(in);
            if (!err.empty()) {
                JObj o; o.str("error", err);
                res.status = 400;
                res.set_content(o.str(), "application/json");
                return;
            }

            auto out = TaskVariant::calculate(in);
            string result = TaskVariant::to_json(out);

            if (!db_run("INSERT INTO works (user_id,datetime,input_json,result_json) "
                   "VALUES (?,?,?,?);",
                   {to_string(uid), now_iso(), req.body, result})) {
                res.status = 500;
                return;
            }
            res.set_content(result, "application/json");
        });

        // ─── GET /works/history-individual ──────────────────────────────────
        svr.Get("/api/v1.1/works/history-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { res.status = 401; return; }

            int limit = MAX_HISTORY_LIMIT;
            if (req.has_param("limit")) {
                try { limit = clamp(stoi(req.get_param_value("limit")), 1, limit); }
                catch (...) {}
            }

            JArr arr;
            for (auto& r : db_all(
                "SELECT id,datetime,input_json,result_json FROM works "
                "WHERE user_id=? AND result_json LIKE ? ORDER BY id DESC LIMIT ?;",
                {to_string(uid), "{\"дивиденд_на_акцию\":%", to_string(limit)})) {
                JObj o;
                o.int_("id", stoll(r[0]));
                o.str("datetime", r[1]);
                o.raw("input", r[2]);
                o.raw("result", r[3]);
                arr.add(o.str());
            }
            res.set_content(arr.str(), "application/json");
        });

        // ─── GET /admin/run-tests-individual ────────────────────────────────
        svr.Get("/api/v1.1/admin/run-tests-individual", [](const Request& req, Response& res) {
            string role, name;
            if (!Auth::auth(req, role, name)) { res.status = 401; return; }
            if (!Auth::admin(role))           { res.status = 403; return; }

            auto tests = run_variant_tests();
            int passed = 0;
            JArr cases;
            for (size_t i = 0; i < tests.size(); ++i) {
                if (tests[i].ok) passed++;
                JObj o;
                o.int_("tc_id", (long long)(i + 1));
                o.str("group", tests[i].group);
                o.str("name", tests[i].name);
                o.str("status", tests[i].ok ? "PASSED" : "FAILED");
                cases.add(o.str());
            }
            int total = (int)tests.size();
            JObj rep;
            rep.str("module", "Калькулятор дивидендной политики компании");
            rep.str("status", passed == total ? "success" : "failed");
            rep.int_("total_tests", total);
            rep.int_("passed", passed);
            rep.int_("failed", total - passed);
            rep.raw("test_cases", cases.str());
            res.set_content(rep.str(), "application/json");
        });
    }
}
