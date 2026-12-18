#include "runtime.h"
#include "io.hpp"

#include "utils/utf8.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" [[noreturn]] void gib_panic(int32_t code);

namespace
{
  using KeyIndex = std::unordered_map<size_t, std::vector<size_t>>;
  struct Object
  {
    bool marked = false;
    int kind;
    int64_t integer = 0;
    double real = 0;
    int64_t tag = 0;
    std::string bytes;
    std::vector<Object *> fields;
    std::vector<std::pair<Object *, Object *>> entries;
    std::unique_ptr<KeyIndex> index;
    int32_t active = 0;
  };

  std::vector<std::unique_ptr<Object>> objects;
  std::vector<void **> roots;
  size_t collectionThreshold = 1024;

  template <class F> auto boundary(F function) -> decltype(function())
  {
    try
    {
      return function();
    }
    catch (...)
    {
      gib_panic(8);
    }
  }

  Object *object(void *value)
  {
    return static_cast<Object *>(value);
  }
  Object *make(int kind)
  {
    auto value = std::make_unique<Object>();
    value->kind = kind;
    if (kind == GIB_RT_DICT)
      value->index = std::make_unique<KeyIndex>();
    auto *result = value.get();
    objects.push_back(std::move(value));
    return result;
  }
  Object *integer(int64_t value, int kind = GIB_RT_I32)
  {
    auto *result = make(kind);
    result->integer = value;
    return result;
  }
  Object *string(std::string bytes)
  {
    auto *result = make(GIB_RT_STR);
    result->bytes = std::move(bytes);
    return result;
  }
  std::vector<char32_t> scalars(const std::string &bytes)
  {
    std::vector<char32_t> result;
    auto text = std::string_view(bytes);
    while (!text.empty())
    {
      const auto scalar = gibc::decodeUtf8(text);
      if (scalar.error)
        gib_panic(7);
      result.push_back(scalar.value);
      text.remove_prefix(scalar.width);
    }
    return result;
  }
  int32_t length(Object *value)
  {
    const auto size = value->kind == GIB_RT_STR    ? scalars(value->bytes).size()
                      : value->kind == GIB_RT_DICT ? value->entries.size()
                                                   : value->fields.size();
    if (size > static_cast<size_t>(INT32_MAX))
      gib_panic(1);
    return static_cast<int32_t>(size);
  }
  void changing(Object *value)
  {
    if (value->active != 0)
      gib_panic(5);
  }
  using Pair = std::pair<Object *, Object *>;
  size_t keyHash(Object *value)
  {
    size_t seed = static_cast<size_t>(value->kind);
    auto combine = [&](size_t item)
    {
      seed ^= item + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
    };
    if (value->kind == GIB_RT_F64)
    {
      uint64_t bits = 0;
      if (std::isnan(value->real))
        bits = 0x7ff8000000000000ULL;
      else if (value->real != 0)
        std::memcpy(&bits, &value->real, sizeof bits);
      combine(std::hash<uint64_t>{}(bits));
    }
    else if (value->kind == GIB_RT_STR)
      combine(std::hash<std::string>{}(value->bytes));
    else if (value->kind <= GIB_RT_UNIT)
      combine(std::hash<int64_t>{}(value->integer));
    else
    {
      combine(std::hash<int64_t>{}(value->tag));
      for (auto *field : value->fields)
        combine(keyHash(field));
    }
    return seed;
  }
  void rebuildIndex(Object *dict)
  {
    dict->index->clear();
    for (size_t i = 0; i < dict->entries.size(); ++i)
      (*dict->index)[keyHash(dict->entries[i].first)].push_back(i);
  }
  size_t find(Object *dict, Object *key);
  bool equal(Object *a, Object *b, bool key, std::set<Pair> &seen)
  {
    if (a->kind != b->kind)
      return false;
    if (a->kind == GIB_RT_F64)
      return a->real == b->real || (key && std::isnan(a->real) && std::isnan(b->real));
    if (a->kind == GIB_RT_STR)
      return a->bytes == b->bytes;
    if (a->kind <= GIB_RT_UNIT)
      return a->integer == b->integer;
    if (a->tag != b->tag || a->fields.size() != b->fields.size() || a->entries.size() != b->entries.size())
      return false;
    if (!seen.emplace(a, b).second)
      return true;
    if (a->kind == GIB_RT_DICT)
    {
      for (const auto &[ak, av] : a->entries)
      {
        const auto position = find(b, ak);
        if (position == b->entries.size() || !equal(av, b->entries[position].second, false, seen))
          return false;
      }
      return true;
    }
    for (size_t i = 0; i < a->fields.size(); ++i)
      if (!equal(a->fields[i], b->fields[i], key, seen))
        return false;
    return true;
  }
  bool equal(Object *a, Object *b, bool key = false)
  {
    std::set<Pair> seen;
    return equal(a, b, key, seen);
  }
  size_t find(Object *dict, Object *key)
  {
    const auto bucket = dict->index->find(keyHash(key));
    if (bucket != dict->index->end())
      for (const auto i : bucket->second)
        if (equal(dict->entries[i].first, key, true))
          return i;
    return dict->entries.size();
  }
  size_t index(Object *key, size_t size, bool end = false)
  {
    if (key->integer < 0 || static_cast<uint64_t>(key->integer) > size ||
        (!end && static_cast<uint64_t>(key->integer) == size))
      gib_panic(3);
    return static_cast<size_t>(key->integer);
  }
  std::string text(Object *value, std::set<Object *> &seen)
  {
    switch (value->kind)
    {
    case GIB_RT_STR:
      return value->bytes;
    case GIB_RT_CHAR:
    {
      std::string result;
      gibc::appendUtf8(result, static_cast<char32_t>(value->integer));
      return result;
    }
    case GIB_RT_BOOL:
      return value->integer ? "true" : "false";
    case GIB_RT_UNIT:
      return "()";
    case GIB_RT_F64:
    {
      std::ostringstream out;
      out.precision(15);
      out << value->real;
      return out.str();
    }
    case GIB_RT_I32:
    case GIB_RT_U32:
    case GIB_RT_I64:
      return std::to_string(value->integer);
    default:
      break;
    }
    if (!seen.insert(value).second)
      return "...";
    std::string result = value->kind == GIB_RT_LIST ? "[" : value->kind == GIB_RT_DICT ? "{" : "(";
    if (value->kind == GIB_RT_DICT)
    {
      for (size_t i = 0; i < value->entries.size(); ++i)
      {
        if (i)
          result += ", ";
        result += text(value->entries[i].first, seen) + ": " + text(value->entries[i].second, seen);
      }
    }
    else
      for (size_t i = 0; i < value->fields.size(); ++i)
      {
        if (i)
          result += ", ";
        result += text(value->fields[i], seen);
      }
    result += value->kind == GIB_RT_LIST ? "]" : value->kind == GIB_RT_DICT ? "}" : ")";
    seen.erase(value);
    return result;
  }
  std::string text(Object *value)
  {
    std::set<Object *> seen;
    return text(value, seen);
  }
}

extern "C"
{
  int64_t gib_rt_frame_enter(void)
  {
    return static_cast<int64_t>(roots.size());
  }
  void gib_rt_root(void **address)
  {
    boundary(
      [&]
      {
        roots.push_back(address);
      });
  }
  void gib_rt_frame_leave(int64_t frame)
  {
    if (frame < 0 || static_cast<uint64_t>(frame) > roots.size())
      gib_panic(8);
    roots.resize(static_cast<size_t>(frame));
  }
  void gib_rt_collect(void)
  {
    boundary(
      [&]
      {
        static const bool stress = std::getenv("GIB_GC_STRESS") != nullptr;
        if (!stress && objects.size() < collectionThreshold)
          return;
        std::vector<Object *> pending;
        auto mark = [&](Object *value)
        {
          if (value && !value->marked)
          {
            value->marked = true;
            pending.push_back(value);
          }
        };
        for (auto **root : roots)
          mark(static_cast<Object *>(*root));
        while (!pending.empty())
        {
          auto *value = pending.back();
          pending.pop_back();
          for (auto *field : value->fields)
            mark(field);
          for (const auto &[key, item] : value->entries)
          {
            mark(key);
            mark(item);
          }
        }
        objects.erase(std::remove_if(objects.begin(), objects.end(),
                                     [](const auto &value)
                                     {
                                       if (!value->marked)
                                         return true;
                                       value->marked = false;
                                       return false;
                                     }),
                      objects.end());
        collectionThreshold = objects.size() > (std::numeric_limits<size_t>::max() - 1024) / 2
                                ? std::numeric_limits<size_t>::max()
                                : objects.size() * 2 + 1024;
      });
  }
  int64_t gib_rt_live_objects(void)
  {
    return static_cast<int64_t>(objects.size());
  }
  void *gib_rt_concat(void *left, void *right)
  {
    return boundary(
      [&]
      {
        return string(object(left)->bytes + object(right)->bytes);
      });
  }
  void *gib_rt_cast(void *value, int32_t kind)
  {
    return boundary(
      [&]() -> Object *
      {
        auto *v = object(value);
        const long double number =
          v->kind == GIB_RT_F64 ? static_cast<long double>(v->real) : static_cast<long double>(v->integer);
        if (kind == GIB_RT_F64)
        {
          auto *result = make(GIB_RT_F64);
          result->real = static_cast<double>(number);
          return result;
        }
        if (kind == GIB_RT_BOOL)
          return integer(number != 0, GIB_RT_BOOL);
        const auto truncated = std::trunc(number);
        const long double upper = kind == GIB_RT_I64    ? std::ldexp(1.0L, 63)
                                  : kind == GIB_RT_U32  ? std::ldexp(1.0L, 32)
                                  : kind == GIB_RT_CHAR ? 0x110000L
                                                        : std::ldexp(1.0L, 31);
        const long double lower = kind == GIB_RT_I64                          ? -std::ldexp(1.0L, 63)
                                  : kind == GIB_RT_U32 || kind == GIB_RT_CHAR ? 0
                                                                              : -std::ldexp(1.0L, 31);
        if (!std::isfinite(truncated) || truncated < lower || truncated >= upper)
          gib_panic(11);
        const auto converted = static_cast<int64_t>(truncated);
        if (kind == GIB_RT_CHAR && !gibc::isUnicodeScalar(static_cast<char32_t>(converted)))
          gib_panic(11);
        return integer(converted, kind);
      });
  }
  void *gib_rt_integer(int64_t value, int32_t kind)
  {
    return boundary(
      [&]
      {
        return integer(value, kind);
      });
  }
  void *gib_rt_float(double value)
  {
    return boundary(
      [&]
      {
        auto *result = make(GIB_RT_F64);
        result->real = value;
        return result;
      });
  }
  int64_t gib_rt_uninteger(void *value)
  {
    return object(value)->integer;
  }
  double gib_rt_unfloat(void *value)
  {
    return object(value)->real;
  }
  void *gib_rt_string(const char *bytes, int64_t size)
  {
    return boundary(
      [&]
      {
        return string(std::string(bytes, static_cast<size_t>(size)));
      });
  }
  void *gib_rt_object(int32_t kind, int64_t tag, int32_t fields)
  {
    return boundary(
      [&]
      {
        auto *result = make(kind);
        result->tag = tag;
        result->fields.resize(fields);
        return result;
      });
  }
  void *gib_rt_field(void *value, int32_t i)
  {
    auto *v = object(value);
    if (i < 0 || static_cast<size_t>(i) >= v->fields.size())
      gib_panic(3);
    return v->fields[static_cast<size_t>(i)];
  }
  void gib_rt_field_set(void *value, int32_t i, void *field)
  {
    auto *v = object(value);
    if (i < 0 || static_cast<size_t>(i) >= v->fields.size())
      gib_panic(3);
    v->fields[static_cast<size_t>(i)] = object(field);
  }
  int64_t gib_rt_tag(void *value)
  {
    return object(value)->tag;
  }
  int32_t gib_rt_length(void *value)
  {
    return boundary(
      [&]
      {
        return length(object(value));
      });
  }
  void *gib_rt_get(void *value, void *key)
  {
    return boundary(
      [&]() -> Object *
      {
        auto *v = object(value);
        auto *k = object(key);
        if (v->kind == GIB_RT_DICT)
        {
          const auto i = find(v, k);
          if (i == v->entries.size())
            gib_panic(4);
          return v->entries[i].second;
        }
        if (v->kind == GIB_RT_STR)
        {
          const auto chars = scalars(v->bytes);
          return integer(chars[index(k, chars.size())], GIB_RT_CHAR);
        }
        return v->fields[index(k, v->fields.size())];
      });
  }
  void gib_rt_set(void *value, void *key, void *item)
  {
    boundary(
      [&]
      {
        auto *v = object(value);
        auto *k = object(key);
        if (v->kind == GIB_RT_DICT)
        {
          const auto i = find(v, k);
          if (i != v->entries.size())
            v->entries[i].second = object(item);
          else
          {
            changing(v);
            v->entries.emplace_back(k, object(item));
            (*v->index)[keyHash(k)].push_back(v->entries.size() - 1);
          }
        }
        else
          v->fields[index(k, v->fields.size())] = object(item);
      });
  }
  uint8_t gib_rt_equal(void *left, void *right)
  {
    return boundary(
      [&]
      {
        return static_cast<uint8_t>(equal(object(left), object(right)));
      });
  }
  void gib_rt_iter_begin(void *value)
  {
    auto *v = object(value);
    if (v->kind == GIB_RT_LIST || v->kind == GIB_RT_DICT)
    {
      if (v->active == INT32_MAX)
        gib_panic(1);
      ++v->active;
    }
  }
  void gib_rt_iter_end(void *value)
  {
    auto *v = object(value);
    if (v->kind == GIB_RT_LIST || v->kind == GIB_RT_DICT)
      --v->active;
  }
  void *gib_rt_iter_get(void *value, int32_t i)
  {
    return boundary(
      [&]() -> Object *
      {
        auto *v = object(value);
        if (v->kind != GIB_RT_DICT)
          return object(gib_rt_get(v, integer(i)));
        const auto position = index(integer(i), v->entries.size());
        auto *pair = make(GIB_RT_TUPLE);
        pair->fields = {v->entries[position].first, v->entries[position].second};
        return pair;
      });
  }
  void *gib_rt_method(void *value, int32_t method, void *first, void *second)
  {
    return boundary(
      [&]() -> Object *
      {
        auto *v = object(value);
        auto *a = object(first);
        auto *b = object(second);
        switch (method)
        {
        case GIB_RT_LEN:
          return integer(length(v));
        case GIB_RT_CONTAINS:
        {
          bool found = false;
          if (v->kind == GIB_RT_STR)
            found = v->bytes.find(a->bytes) != std::string::npos;
          else if (v->kind == GIB_RT_DICT)
            found = find(v, a) != v->entries.size();
          else
            for (auto *item : v->fields)
              if (equal(item, a))
              {
                found = true;
                break;
              }
          return integer(found, GIB_RT_BOOL);
        }
        case GIB_RT_SPLIT:
        {
          auto *result = make(GIB_RT_LIST);
          if (a->bytes.empty())
          {
            for (auto c : scalars(v->bytes))
            {
              std::string s;
              gibc::appendUtf8(s, c);
              result->fields.push_back(string(s));
            }
            return result;
          }
          size_t start = 0;
          for (;;)
          {
            const auto end = v->bytes.find(a->bytes, start);
            result->fields.push_back(string(v->bytes.substr(start, end == std::string::npos ? end : end - start)));
            if (end == std::string::npos)
              break;
            start = end + a->bytes.size();
          }
          return result;
        }
        case GIB_RT_PUSH:
          changing(v);
          v->fields.push_back(a);
          return integer(0, GIB_RT_UNIT);
        case GIB_RT_POP:
        {
          changing(v);
          if (v->fields.empty())
            gib_panic(3);
          auto *result = v->fields.back();
          v->fields.pop_back();
          return result;
        }
        case GIB_RT_INSERT:
        {
          const auto i = index(a, v->fields.size(), true);
          changing(v);
          v->fields.insert(v->fields.begin() + i, b);
          return integer(0, GIB_RT_UNIT);
        }
        case GIB_RT_REMOVE:
        {
          if (v->kind == GIB_RT_DICT)
          {
            const auto i = find(v, a);
            if (i != v->entries.size())
            {
              changing(v);
              v->entries.erase(v->entries.begin() + i);
              rebuildIndex(v);
            }
            return integer(0, GIB_RT_UNIT);
          }
          const auto i = index(a, v->fields.size());
          changing(v);
          auto *result = v->fields[i];
          v->fields.erase(v->fields.begin() + i);
          return result;
        }
        case GIB_RT_CLONE:
        {
          auto *copy = make(v->kind);
          copy->fields = v->fields;
          copy->entries = v->entries;
          if (v->index)
            *copy->index = *v->index;
          return copy;
        }
        case GIB_RT_KEYS:
        case GIB_RT_VALUES:
        {
          auto *result = make(GIB_RT_LIST);
          for (auto entry : v->entries)
            result->fields.push_back(method == GIB_RT_KEYS ? entry.first : entry.second);
          return result;
        }
        case GIB_RT_TO_STR:
          return string(text(v));
        default:
        {
          auto *result = make(GIB_RT_F64);
          switch (method)
          {
          case GIB_RT_SQRT:
            result->real = std::sqrt(v->real);
            break;
          case GIB_RT_ABS:
            result->real = std::fabs(v->real);
            break;
          case GIB_RT_FLOOR:
            result->real = std::floor(v->real);
            break;
          case GIB_RT_CEIL:
            result->real = std::ceil(v->real);
            break;
          case GIB_RT_POW:
            result->real = std::pow(v->real, a->real);
            break;
          default:
            gib_panic(8);
          }
          return result;
        }
        }
      });
  }
  void *gib_rt_range(int64_t first, int64_t last, int64_t step, int32_t kind, uint8_t inclusive)
  {
    return boundary(
      [&]
      {
        if (step == 0)
          gib_panic(6);
        const int64_t maximum = kind == GIB_RT_I64 ? INT64_MAX : kind == GIB_RT_U32 ? UINT32_MAX : INT32_MAX;
        const int64_t minimum = kind == GIB_RT_I64 ? INT64_MIN : kind == GIB_RT_U32 ? 0 : INT32_MIN;
        auto *result = make(GIB_RT_LIST);
        auto current = first;
        while (step > 0 ? (inclusive ? current <= last : current < last)
                        : (inclusive ? current >= last : current > last))
        {
          result->fields.push_back(integer(current, kind));
          if (current == last || (step > 0 ? current > maximum - step : current < minimum - step))
            break;
          current += step;
        }
        return result;
      });
  }
  void gib_rt_print(void *format, void *arguments, uint8_t error)
  {
    boundary(
      [&]
      {
        const auto &fmt = object(format)->bytes;
        const auto &args = object(arguments)->fields;
        std::string result;
        size_t argument = 0;
        for (size_t i = 0; i < fmt.size(); ++i)
        {
          if (fmt[i] == '{')
          {
            if (i + 1 >= fmt.size() || fmt[i + 1] != '}' || argument == args.size())
              gib_panic(7);
            result += text(args[argument++]);
            ++i;
          }
          else if (fmt[i] == '}')
            gib_panic(7);
          else
            result += fmt[i];
        }
        if (argument != args.size())
          gib_panic(7);
        result += '\n';
        gibc::runtime::write(result, error != 0);
      });
  }
  void *gib_rt_input(void *prompt)
  {
    return boundary(
      [&]
      {
        gibc::runtime::write(prompt ? std::string_view(object(prompt)->bytes) : std::string_view{});
        auto [present, line] = gibc::runtime::readLine();
        auto *result = make(GIB_RT_TUPLE);
        result->fields = {integer(present, GIB_RT_BOOL), string(std::move(line))};
        return result;
      });
  }
  void gib_rt_shutdown(void)
  {
    roots.clear();
    objects.clear();
    collectionThreshold = 1024;
  }
}
