#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "tessera/kernel.hpp"

namespace tessera {

static const Json kNull;

double Json::number() const {
  if (type_ == Type::Number) return n_;
  if (type_ == Type::Bool) return b_ ? 1 : 0;
  throw Error("expected a number");
}
bool Json::boolean() const {
  if (type_ == Type::Bool) return b_;
  if (type_ == Type::Number) return n_ != 0;
  throw Error("expected a boolean");
}
const std::string& Json::string() const {
  if (type_ != Type::String) throw Error("expected a string");
  return s_;
}
size_t Json::size() const { return type_ == Type::Array ? arr_.size() : type_ == Type::Object ? obj_.size() : 0; }

Json& Json::operator[](const std::string& key) {
  if (type_ == Type::Null) type_ = Type::Object;
  if (type_ != Type::Object) throw Error("expected an object");
  for (auto& [k, v] : obj_)
    if (k == key) return v;
  obj_.emplace_back(key, Json());
  return obj_.back().second;
}
const Json& Json::get(const std::string& key) const {
  if (type_ != Type::Object) return kNull;
  for (const auto& [k, v] : obj_)
    if (k == key) return v;
  return kNull;
}
Json& Json::push(Json v) {
  if (type_ == Type::Null) type_ = Type::Array;
  if (type_ != Type::Array) throw Error("expected an array");
  arr_.push_back(std::move(v));
  return arr_.back();
}
double Json::num(const std::string& key, double fallback) const {
  const Json& v = get(key);
  if (v.is_null()) return fallback;
  if (!v.is_number() || !std::isfinite(v.n_)) throw Error("'" + key + "' must be a finite number");
  return v.n_;
}
int Json::integer(const std::string& key, int fallback) const {
  double v = num(key, fallback);
  if (v != std::floor(v) || std::fabs(v) > 2147483647.0) throw Error("'" + key + "' must be an integer");
  return int(v);
}
bool Json::flag(const std::string& key, bool fallback) const {
  const Json& v = get(key);
  if (v.is_null()) return fallback;
  if (!v.is_bool()) throw Error("'" + key + "' must be true or false");
  return v.b_;
}
std::string Json::text(const std::string& key, const std::string& fallback) const {
  const Json& v = get(key);
  if (v.is_null()) return fallback;
  if (!v.is_string()) throw Error("'" + key + "' must be a string");
  return v.s_;
}

// ---------------------------------------------------------------- parse
namespace {
struct Parser {
  const char* p;
  const char* end;
  [[noreturn]] void fail(const char* what) {
    throw Error(std::string("JSON: ") + what + " near '" + std::string(p, std::min<size_t>(16, end - p)) + "'");
  }
  void space() {
    while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
  }
  bool eat(const char* word) {
    size_t n = std::strlen(word);
    if (size_t(end - p) >= n && std::memcmp(p, word, n) == 0) {
      p += n;
      return true;
    }
    return false;
  }
  static void utf8(std::string& out, uint32_t c) {
    if (c < 0x80) out += char(c);
    else if (c < 0x800) out += char(0xC0 | c >> 6), out += char(0x80 | (c & 63));
    else if (c < 0x10000) out += char(0xE0 | c >> 12), out += char(0x80 | (c >> 6 & 63)), out += char(0x80 | (c & 63));
    else out += char(0xF0 | c >> 18), out += char(0x80 | (c >> 12 & 63)), out += char(0x80 | (c >> 6 & 63)), out += char(0x80 | (c & 63));
  }
  uint32_t hex4() {
    if (end - p < 4) fail("bad escape");
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
      char c = *p++;
      v = v * 16 + (c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : (fail("bad escape"), 0));
    }
    return v;
  }
  std::string str() {
    std::string out;
    ++p;
    while (p < end && *p != '"') {
      char c = *p++;
      if (c != '\\') { out += c; continue; }
      if (p >= end) fail("bad escape");
      switch (char e = *p++) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          uint32_t c1 = hex4();
          if (c1 >= 0xD800 && c1 < 0xDC00 && eat("\\u")) c1 = 0x10000 + ((c1 - 0xD800) << 10) + (hex4() - 0xDC00);
          utf8(out, c1);
          break;
        }
        default: out += e;
      }
    }
    if (p >= end) fail("unterminated string");
    ++p;
    return out;
  }
  Json value(int depth) {
    if (depth > 256) fail("nesting too deep");
    space();
    if (p >= end) fail("unexpected end");
    if (*p == '{') {
      ++p;
      Json o = Json::object();
      space();
      if (p < end && *p == '}') return ++p, o;
      for (;;) {
        space();
        if (p >= end || *p != '"') fail("expected key");
        std::string k = str();
        space();
        if (p >= end || *p++ != ':') fail("expected ':'");
        o[k] = value(depth + 1);
        space();
        if (p < end && *p == ',') { ++p; continue; }
        if (p < end && *p == '}') return ++p, o;
        fail("expected ',' or '}'");
      }
    }
    if (*p == '[') {
      ++p;
      Json a = Json::array();
      space();
      if (p < end && *p == ']') return ++p, a;
      for (;;) {
        a.push(value(depth + 1));
        space();
        if (p < end && *p == ',') { ++p; continue; }
        if (p < end && *p == ']') return ++p, a;
        fail("expected ',' or ']'");
      }
    }
    if (*p == '"') return Json(str());
    if (eat("true")) return Json(true);
    if (eat("false")) return Json(false);
    if (eat("null")) return Json();
    char* stop = nullptr;
    double v = std::strtod(p, &stop);
    if (stop == p) fail("unexpected token");
    p = stop;
    return Json(v);
  }
};

void escape(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          out += buf;
        } else out += char(c);
    }
  }
  out += '"';
}

void write(std::string& out, const Json& j, int indent, int level) {
  auto line = [&](int l) {
    if (indent < 0) return;
    out += '\n';
    out.append(size_t(indent * l), ' ');
  };
  switch (j.type()) {
    case Json::Type::Null: out += "null"; break;
    case Json::Type::Bool: out += j.boolean() ? "true" : "false"; break;
    case Json::Type::Number: {
      double v = j.number();
      if (!std::isfinite(v)) { out += "null"; break; }
      char buf[32];
      if (v == std::floor(v) && std::fabs(v) < 1e15) std::snprintf(buf, sizeof buf, "%.0f", v);
      else std::snprintf(buf, sizeof buf, "%.9g", v);
      out += buf;
      break;
    }
    case Json::Type::String: escape(out, j.string()); break;
    case Json::Type::Array: {
      out += '[';
      bool flat = true;
      for (const auto& v : j.items()) flat = flat && !v.is_array() && !v.is_object();
      for (size_t i = 0; i < j.size(); ++i) {
        if (i) out += ',';
        if (!flat) line(level + 1);
        write(out, j[i], indent, level + 1);
      }
      if (!flat && j.size()) line(level);
      out += ']';
      break;
    }
    case Json::Type::Object: {
      out += '{';
      size_t i = 0;
      for (const auto& [k, v] : j.members()) {
        if (i++) out += ',';
        line(level + 1);
        escape(out, k);
        out += indent < 0 ? ":" : ": ";
        write(out, v, indent, level + 1);
      }
      if (j.size()) line(level);
      out += '}';
      break;
    }
  }
}
}  // namespace

Json Json::parse(const std::string& text) {
  Parser ps{text.data(), text.data() + text.size()};
  Json v = ps.value(0);
  ps.space();
  if (ps.p != ps.end) ps.fail("trailing characters");
  return v;
}

std::string Json::dump(int indent) const {
  std::string out;
  write(out, *this, indent, 0);
  return out;
}

}  // namespace tessera
