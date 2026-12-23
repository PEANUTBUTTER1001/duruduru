#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace dd {
std::string utf8(const std::wstring& w) {
    std::string r;
    for (size_t i = 0; i < w.size(); ++i) {
        uint32_t c = (uint16_t)w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size() && (uint16_t)w[i + 1] >= 0xDC00 && (uint16_t)w[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + ((uint16_t)w[++i] - 0xDC00);
        else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        if (c < 0x80) r += (char)c;
        else if (c < 0x800) r += (char)(0xC0 | c >> 6), r += (char)(0x80 | (c & 63));
        else if (c < 0x10000) r += (char)(0xE0 | c >> 12), r += (char)(0x80 | (c >> 6 & 63)), r += (char)(0x80 | (c & 63));
        else r += (char)(0xF0 | c >> 18), r += (char)(0x80 | (c >> 12 & 63)), r += (char)(0x80 | (c >> 6 & 63)), r += (char)(0x80 | (c & 63));
    }
    return r;
}
std::wstring wide(const std::string& s) {
    std::wstring r;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i++];
        int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0) { r += (wchar_t)0xFFFD; continue; }
        uint32_t v = n == 0 ? c : c & (0x3F >> n);
        for (int k = 0; k < n; ++k) {
            if (i >= s.size() || ((unsigned char)s[i] & 0xC0) != 0x80) { v = 0xFFFD; break; }
            v = v << 6 | ((unsigned char)s[i++] & 0x3F);
        }
        if (v >= 0x10000) v -= 0x10000, r += (wchar_t)(0xD800 + (v >> 10)), r += (wchar_t)(0xDC00 + (v & 1023));
        else r += (wchar_t)v;
    }
    return r;
}

const Json& Json::operator[](const std::string& k) const {
    static const Json none;
    for (auto& [key, v] : o)
        if (key == k) return v;
    return none;
}
int Json::num(int def) const { return type == Num && std::isfinite(n) && std::fabs(n) < 1e9 ? (int)n : def; }

static std::string quote(const std::string& s) {
    std::string r = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') r += '\\', r += (char)c;
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); r += b; }
        else r += (char)c;
    }
    return r + '"';
}
std::string Json::dump(int d) const {
    std::string pad(d * 2 + 2, ' '), end(d * 2, ' '), r;
    switch (type) {
        case Null: return "null";
        case Bool: return b ? "true" : "false";
        case Num: { char t[32]; std::snprintf(t, sizeof t, "%.10g", n); return t; }
        case Str: return quote(s);
        case Arr:
            if (a.empty()) return "[]";
            for (auto& v : a) r += (r.empty() ? "" : ",\n") + pad + v.dump(d + 1);
            return "[\n" + r + "\n" + end + "]";
        case Obj:
            if (o.empty()) return "{}";
            for (auto& [k, v] : o) r += (r.empty() ? "" : ",\n") + pad + quote(k) + ": " + v.dump(d + 1);
            return "{\n" + r + "\n" + end + "}";
    }
    return "null";
}

namespace {
struct Parser {
    const std::string& t;
    size_t i = 0;
    int depth = 0;
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i; }
    bool lit(const char* w) { std::string s = w; if (t.compare(i, s.size(), s)) return false; i += s.size(); return true; }
    bool hex(uint32_t& v) {
        v = 0;
        for (int k = 0; k < 4; ++k, ++i) {
            if (i >= t.size()) return false;
            char c = t[i];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v << 4 | d;
        }
        return true;
    }
    bool str(std::string& out) {
        if (i >= t.size() || t[i] != '"') return false;
        for (++i; i < t.size();) {
            char c = t[i++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (i >= t.size()) return false;
            c = t[i++];
            if (c == 'u') {
                uint32_t v, w;
                if (!hex(v)) return false;
                std::wstring u(1, (wchar_t)v);
                if (v >= 0xD800 && v < 0xDC00 && i + 1 < t.size() && t[i] == '\\' && t[i + 1] == 'u') { i += 2; if (!hex(w)) return false; u += (wchar_t)w; }
                out += utf8(u);
            } else {
                const char *from = "\"\\/bfnrt", *to = "\"\\/\b\f\n\r\t";
                const char* p = c ? strchr(from, c) : nullptr;
                if (!p) return false;
                out += to[p - from];
            }
        }
        return false;
    }
    static const char* strchr(const char* s, char c) { for (; *s; ++s) if (*s == c) return s; return nullptr; }
    bool value(Json& v) {
        ws();
        if (i >= t.size() || ++depth > 40) return false;
        bool ok = false;
        char c = t[i];
        if (c == '{' || c == '[') {
            char close = c == '{' ? '}' : ']';
            v = c == '{' ? Json::obj() : Json::arr();
            ++i, ws();
            if (i < t.size() && t[i] == close) ++i, ok = true;
            else
                while (true) {
                    Json x;
                    std::string k;
                    if (c == '{') { ws(); if (!str(k)) break; ws(); if (i >= t.size() || t[i++] != ':') break; }
                    if (!value(x)) break;
                    if (c == '{') v.set(k, std::move(x)); else v.a.push_back(std::move(x));
                    ws();
                    if (i >= t.size()) break;
                    if (t[i] == close) { ++i, ok = true; break; }
                    if (t[i++] != ',') break;
                }
        } else if (c == '"') { v.type = Json::Str; ok = str(v.s); }
        else if (lit("true")) v = Json(true), ok = true;
        else if (lit("false")) v = Json(false), ok = true;
        else if (lit("null")) v = Json(), ok = true;
        else {
            const char* b = t.c_str() + i;
            char* e = nullptr;
            double d = std::strtod(b, &e);
            if (e != b) v = Json(d), i += e - b, ok = true;
        }
        --depth;
        return ok;
    }
};
}  // namespace
bool Json::parse(const std::string& text, Json& out) {
    Parser p{text};
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) p.i = 3;
    if (!p.value(out)) return false;
    p.ws();
    return p.i == text.size();
}
}  // namespace dd
