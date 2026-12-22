// 저장 파일에 필요한 만큼만 지원하는 작은 JSON
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace dd {
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;

    Json() = default;
    Json(bool v) : type(Bool), b(v) {}
    Json(int v) : type(Num), n(v) {}
    Json(double v) : type(Num), n(v) {}
    Json(std::string v) : type(Str), s(std::move(v)) {}
    static Json arr() { Json j; j.type = Arr; return j; }
    static Json obj() { Json j; j.type = Obj; return j; }

    void set(const std::string& k, Json v) { o.emplace_back(k, std::move(v)); }
    const Json& operator[](const std::string& k) const;
    int num(int def = 0) const;
    bool boolean(bool def = false) const { return type == Bool ? b : def; }
    std::string dump(int indent = 0) const;
    static bool parse(const std::string& text, Json& out);
};
std::string utf8(const std::wstring& w);
std::wstring wide(const std::string& s);
}  // namespace dd
