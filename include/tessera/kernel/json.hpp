// JSON values and the error type every op raises.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tessera {

constexpr const char* kVersion = "0.1.0";
constexpr int kAbi = 1;

// ---------------------------------------------------------------- JSON
class Json {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };
  using Members = std::vector<std::pair<std::string, Json>>;

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool v) : type_(Type::Bool), b_(v) {}
  Json(int v) : type_(Type::Number), n_(v) {}
  Json(unsigned v) : type_(Type::Number), n_(v) {}
  Json(long v) : type_(Type::Number), n_(double(v)) {}
  Json(long long v) : type_(Type::Number), n_(double(v)) {}
  Json(unsigned long v) : type_(Type::Number), n_(double(v)) {}
  Json(unsigned long long v) : type_(Type::Number), n_(double(v)) {}
  Json(double v) : type_(Type::Number), n_(v) {}
  Json(float v) : type_(Type::Number), n_(v) {}
  Json(const char* v) : type_(Type::String), s_(v) {}
  Json(std::string v) : type_(Type::String), s_(std::move(v)) {}
  static Json array() { Json j; j.type_ = Type::Array; return j; }
  static Json object() { Json j; j.type_ = Type::Object; return j; }
  template <class T>
  static Json list(const std::vector<T>& v) {
    Json j = array();
    j.arr_.reserve(v.size());
    for (const auto& x : v) j.push(Json(x));
    return j;
  }

  static Json parse(const std::string& text);
  std::string dump(int indent = -1) const;

  Type type() const { return type_; }
  bool is_null() const { return type_ == Type::Null; }
  bool is_bool() const { return type_ == Type::Bool; }
  bool is_number() const { return type_ == Type::Number; }
  bool is_string() const { return type_ == Type::String; }
  bool is_array() const { return type_ == Type::Array; }
  bool is_object() const { return type_ == Type::Object; }

  double number() const;
  bool boolean() const;
  const std::string& string() const;
  size_t size() const;

  // Object access. operator[] inserts; get() never throws and returns null.
  Json& operator[](const std::string& key);
  const Json& get(const std::string& key) const;
  bool has(const std::string& key) const { return !get(key).is_null(); }
  const Members& members() const { return obj_; }

  // Array access.
  Json& operator[](size_t i) { return arr_.at(i); }
  const Json& operator[](size_t i) const { return arr_.at(i); }
  const std::vector<Json>& items() const { return arr_; }
  Json& push(Json v);
  void reserve(size_t count) { arr_.reserve(count); }

  // Typed reads with defaults. They throw Error on a wrong type.
  double num(const std::string& key, double fallback) const;
  int integer(const std::string& key, int fallback) const;
  bool flag(const std::string& key, bool fallback) const;
  std::string text(const std::string& key, const std::string& fallback) const;

 private:
  Type type_ = Type::Null;
  bool b_ = false;
  double n_ = 0;
  std::string s_;
  std::vector<Json> arr_;
  Members obj_;
};

struct Error : std::runtime_error {
  using std::runtime_error::runtime_error;
};

}  // namespace tessera
