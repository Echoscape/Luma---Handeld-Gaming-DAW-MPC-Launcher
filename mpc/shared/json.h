// json.h - just enough JSON for Luma's songs.   SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace json {
struct Value {
    enum Kind { Null, Number, String, List, Object } kind = Null; double n = 0; std::string s; std::vector<Value> v; std::map<std::string, Value> o;
    const Value& operator[](const char* k) const { static const Value none; auto i = o.find(k); return i == o.end() ? none : i->second; }
    const Value& operator[](size_t i) const { static const Value none; return i < v.size() ? v[i] : none; }
    size_t size() const { return v.size(); }
    bool is(Kind k) const { return kind == k; }
    double num(double def, double lo, double hi) const { const double x = kind == Number && std::isfinite(n) ? n : def; return x < lo ? lo : x > hi ? hi : x; }
    int in(int def, int lo, int hi) const { return (int)std::lround(num(def, lo, hi)); }
};
class Parser {
public:
    explicit Parser(const std::string& t) : p_(t.c_str()), e_(p_ + t.size()) {}
    bool parse(Value& v) { return value(v, 0) && (space(), p_ == e_); }
private:
    const char *p_, *e_;
    void space() { while (p_ < e_ && std::strchr(" \t\r\n", *p_) && *p_) ++p_; }
    bool word(const char* w) { const size_t n = std::strlen(w); if ((size_t)(e_ - p_) < n || std::strncmp(p_, w, n)) return false; p_ += n; return true; }
    bool text(std::string& s)
    {
        if (p_ >= e_ || *p_ != '"') return false; ++p_;
        while (p_ < e_ && *p_ != '"') {
            if (*p_ != '\\') { s += *p_++; continue; }
            if (++p_ >= e_) return false;
            const char c = *p_++;
            if (c == 'u') { if (e_ - p_ < 4) return false; unsigned u = (unsigned)std::strtoul(std::string(p_, 4).c_str(), nullptr, 16); p_ += 4; if (u < 0x80) s += (char)u; else if (u < 0x800) { s += (char)(0xc0 | u >> 6); s += (char)(0x80 | (u & 63)); } else { s += (char)(0xe0 | u >> 12); s += (char)(0x80 | (u >> 6 & 63)); s += (char)(0x80 | (u & 63)); } }
            else s += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' || c == 'f' ? ' ' : c;
        }
        if (p_ >= e_) return false; ++p_; return true;
    }
    bool value(Value& v, int deep)
    {
        space(); if (p_ >= e_ || deep > 32) return false;
        if (*p_ == '"') { v.kind = Value::String; return text(v.s); }
        if (*p_ == '[') { ++p_; v.kind = Value::List; space(); if (p_ < e_ && *p_ == ']') { ++p_; return true; } while (true) { v.v.emplace_back(); if (!value(v.v.back(), deep + 1)) return false; space(); if (p_ >= e_) return false; if (*p_ == ',') { ++p_; continue; } if (*p_ == ']') { ++p_; return true; } return false; } }
        if (*p_ == '{') { ++p_; v.kind = Value::Object; space(); if (p_ < e_ && *p_ == '}') { ++p_; return true; } while (true) { space(); std::string k; if (!text(k)) return false; space(); if (p_ >= e_ || *p_++ != ':') return false; if (!value(v.o[k], deep + 1)) return false; space(); if (p_ >= e_) return false; if (*p_ == ',') { ++p_; continue; } if (*p_ == '}') { ++p_; return true; } return false; } }
        if (word("null")) return true;
        if (word("true")) { v.kind = Value::Number; v.n = 1; return true; }
        if (word("false")) { v.kind = Value::Number; return true; }
        char* end; v.n = std::strtod(p_, &end); if (end == p_ || end > e_) return false; v.kind = Value::Number; p_ = end; return true;
    }
};
inline std::string quote(const std::string& s) { std::string o = "\""; for (const char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 32) o += ' '; else o += c; } return o + "\""; }
inline std::string number(double v) { char b[32]; std::snprintf(b, sizeof b, "%.4f", v); std::string s = b; while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); return s == "-0" ? "0" : s; }
} // namespace json
