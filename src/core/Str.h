#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <vector>

class StrList;

// A std::string with the few conveniences the tools use for messages: arg() substitution of %1..%9
// (the lowest-numbered marker is replaced), number(), trimmed(), split(), remove(), toFloat().
// Text is UTF-8. Numbers always use "." (the program never calls setlocale).
class Str : public std::string {
public:
    Str() = default;
    Str(const char* s) : std::string(s ? s : "") {}
    Str(const std::string& s) : std::string(s) {}
    Str(std::string&& s) : std::string(std::move(s)) {}

    bool isEmpty() const { return empty(); }
    const std::string& toStdString() const { return *this; }

    static Str number(double v, char format = 'g', int precision = 6) {
        char fmt[8] = {'%', '.', '*', format, 0};
        char buf[64];
        std::snprintf(buf, sizeof buf, fmt, precision, v);
        return Str(buf);
    }

    // %1..%9 substitution: replaces the lowest marker still present.
    Str arg(const Str& a) const {
        int best = 10;
        for (size_t i = 0; i + 1 < size(); ++i)
            if ((*this)[i] == '%' && (*this)[i + 1] >= '1' && (*this)[i + 1] <= '9') best = std::min(best, (*this)[i + 1] - '0');
        if (best == 10) return *this;
        Str out;
        for (size_t i = 0; i < size(); ++i) {
            if ((*this)[i] == '%' && i + 1 < size() && (*this)[i + 1] - '0' == best) {
                out += a;
                ++i;
            } else {
                out += (*this)[i];
            }
        }
        return out;
    }
    Str arg(const char* a) const { return arg(Str(a)); }
    Str arg(const std::string& a) const { return arg(Str(a)); }
    Str arg(bool v) const { return arg(Str(v ? "1" : "0")); }
    template <class T, typename std::enable_if<std::is_integral<T>::value && !std::is_same<T, bool>::value, int>::type = 0>
    Str arg(T v) const {
        return arg(Str(std::to_string(static_cast<long long>(v))));
    }
    template <class T, typename std::enable_if<std::is_floating_point<T>::value, int>::type = 0>
    Str arg(T v) const {
        return arg(number(static_cast<double>(v), 'g', 6));
    }
    template <class A, class B, class... R>
    Str arg(const A& a, const B& b, const R&... r) const {
        return arg(a).arg(b, r...);
    }

    Str trimmed() const {
        const size_t b = find_first_not_of(" \t\r\n");
        if (b == npos) return Str();
        const size_t e = find_last_not_of(" \t\r\n");
        return Str(substr(b, e - b + 1));
    }
    Str& remove(const std::string& what) {
        if (what.empty()) return *this;
        size_t p;
        while ((p = find(what)) != npos) erase(p, what.size());
        return *this;
    }
    // Removes every occurrence of `what`, ignoring ASCII case.
    Str& removeNoCase(const std::string& what) {
        auto low = [](std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a'); return s; };
        const std::string needle = low(what);
        std::string h = low(*this), cur = *this;
        size_t p;
        while (!needle.empty() && (p = h.find(needle)) != npos) {
            cur.erase(p, needle.size());
            h.erase(p, needle.size());
        }
        assign(cur);
        return *this;
    }
    Str& replace(char from, char to) { std::replace(begin(), end(), from, to); return *this; }

    // Splits at any of the characters in `separators`. Empty pieces are kept.
    StrList split(const char* separators) const;

    bool startsWith(char c) const { return !empty() && front() == c; }
    bool startsWith(const std::string& p) const { return compare(0, p.size(), p) == 0; }
    bool endsWith(char c) const { return !empty() && back() == c; }
    bool endsWith(const std::string& p) const { return size() >= p.size() && compare(size() - p.size(), p.size(), p) == 0; }
    Str& chop(size_t n) { erase(n >= size() ? 0 : size() - n); return *this; }

    // The whole text must be a number (like QString::toFloat(&ok)).
    float toFloat(bool* ok = nullptr) const {
        char* end = nullptr;
        const std::string t = trimmed();
        const double v = t.empty() ? 0.0 : std::strtod(t.c_str(), &end);
        const bool good = !t.empty() && end && *end == 0;
        if (ok) *ok = good;
        return good ? float(v) : 0.f;
    }
    int toInt(bool* ok = nullptr) const {
        char* end = nullptr;
        const std::string t = trimmed();
        const long v = t.empty() ? 0 : std::strtol(t.c_str(), &end, 10);
        const bool good = !t.empty() && end && *end == 0;
        if (ok) *ok = good;
        return good ? int(v) : 0;
    }
};

// A list of strings (what split() returns).
class StrList : public std::vector<Str> {
public:
    using std::vector<Str>::vector;
    bool isEmpty() const { return empty(); }
};

inline StrList Str::split(const char* separators) const {
    StrList out;
    std::string cur;
    const std::string seps(separators);
    for (char c : *this) {
        if (seps.find(c) != npos) {
            out.push_back(Str(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(Str(cur));
    return out;
}
