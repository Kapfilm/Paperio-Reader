#pragma once

#include <ArduinoJson.h>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace textadv {
namespace translation_reader_detail {
// Locate JSON token boundaries without materializing the large translation
// object. Actual string decoding (including Unicode) belongs to ArduinoJson.
class Tokens {
 public:
  Tokens(const char* input, size_t size) : input(input), size(size) {}
  void whitespace() {
    while (at < size && (input[at] == ' ' || input[at] == '\t' || input[at] == '\r' || input[at] == '\n')) ++at;
  }
  bool take(char c) {
    whitespace();
    if (at == size || input[at] != c) return false;
    ++at;
    return true;
  }
  bool quoted(size_t& begin, size_t& end) {
    whitespace();
    begin = at;
    if (at == size || input[at++] != '"') return false;
    while (at < size) {
      const unsigned char c = input[at++];
      if (c == '"') { end = at; return true; }
      if (c < 0x20) return false;
      if (c != '\\') continue;
      if (at == size) return false;
      const char escape = input[at++];
      if (escape == 'u') {
        for (unsigned i = 0; i < 4; ++i) {
          if (at == size) return false;
          const char hex = input[at++];
          if (!((hex >= '0' && hex <= '9') || (hex >= 'a' && hex <= 'f') || (hex >= 'A' && hex <= 'F'))) return false;
        }
      } else if (escape != '"' && escape != '\\' && escape != '/' && escape != 'b' &&
                 escape != 'f' && escape != 'n' && escape != 'r' && escape != 't') return false;
    }
    return false;
  }
  bool value(unsigned depth = 0) {
    if (depth > 16) return false;
    whitespace();
    if (at == size) return false;
    if (input[at] == '"') { size_t begin, end; return quoted(begin, end); }
    if (input[at] == '{' || input[at] == '[') {
      const bool object = input[at++] == '{';
      const char close = object ? '}' : ']';
      if (take(close)) return true;
      do {
        if (object) {
          size_t begin, end;
          if (!quoted(begin, end) || !take(':')) return false;
        }
        if (!value(depth + 1)) return false;
        if (take(close)) return true;
      } while (take(','));
      return false;
    }
    for (const auto literal : {std::string_view("true"), std::string_view("false"), std::string_view("null")}) {
      if (size - at >= literal.size() && std::string_view(input + at, literal.size()) == literal) {
        at += literal.size();
        return true;
      }
    }
    const size_t begin = at;
    if (input[at] == '-') ++at;
    if (at == size) return false;
    if (input[at] == '0') ++at;
    else {
      if (input[at] < '1' || input[at] > '9') return false;
      while (at < size && input[at] >= '0' && input[at] <= '9') ++at;
    }
    if (at < size && input[at] == '.') {
      ++at;
      const size_t digits = at;
      while (at < size && input[at] >= '0' && input[at] <= '9') ++at;
      if (digits == at) return false;
    }
    if (at < size && (input[at] == 'e' || input[at] == 'E')) {
      ++at;
      if (at < size && (input[at] == '+' || input[at] == '-')) ++at;
      const size_t digits = at;
      while (at < size && input[at] >= '0' && input[at] <= '9') ++at;
      if (digits == at) return false;
    }
    return at > begin;
  }
  bool done() { whitespace(); return at == size; }
  const char* input;
  const size_t size;
  size_t at = 0;
};

inline bool decodeString(Tokens& tokens, JsonDocument& scratch) {
  size_t begin, end;
  if (!tokens.quoted(begin, end)) return false;
  scratch.clear();
  return !deserializeJson(scratch, tokens.input + begin, end - begin) && scratch.is<JsonString>();
}
}  // namespace translation_reader_detail

// Scratch holds only one decoded key/value, so ArduinoJson's deduplicating
// string pool never grows with the thousands of translations. The sink must
// COPY each value before returning (scratch is reused), validate story-specific
// bounds/embedded NULs, and reject duplicate numeric addresses in its index.
template<class Sink>
bool parseTranslations(const char* json, size_t size, JsonDocument& scratch, Sink&& sink, std::string& error) {
  using namespace translation_reader_detail;
  error.clear();
  const auto fail = [&]() { if (error.empty()) error = "Некорректная таблица перевода"; return false; };
  if (!json) return fail();
  Tokens tokens(json, size);
  if (!tokens.take('{')) return fail();
  bool found = false;
  size_t entries = 0;
  if (tokens.take('}')) return fail();
  do {
    if (!decodeString(tokens, scratch)) return fail();
    const JsonString name = scratch.as<JsonString>();
    const bool table = std::string_view(name.c_str(), name.size()) == "strings";
    if (!tokens.take(':')) return fail();
    if (!table) {
      if (!tokens.value()) return fail();
    } else {
      if (found || !tokens.take('{')) return fail();
      found = true;
      if (!tokens.take('}')) {
        do {
          if (!decodeString(tokens, scratch)) return fail();
          const JsonString key = scratch.as<JsonString>();
          if (!key.size() || key.size() > 6) return fail();
          uint64_t address = 0;
          for (size_t i = 0; i < key.size(); ++i) {
            const char c = key.c_str()[i];
            if (c < '0' || c > '9') return fail();
            address = address * 10 + c - '0';
          }
          if (address > std::numeric_limits<uint32_t>::max() || ++entries > 8192 ||
              !tokens.take(':') || !decodeString(tokens, scratch)) return fail();
          const JsonString value = scratch.as<JsonString>();
          if (!sink(static_cast<uint32_t>(address), value.c_str(), value.size())) return fail();
          if (tokens.take('}')) break;
          if (!tokens.take(',')) return fail();
        } while (true);
      }
    }
    if (tokens.take('}')) return found && tokens.done() ? true : fail();
  } while (tokens.take(','));
  return fail();
}
}  // namespace textadv
