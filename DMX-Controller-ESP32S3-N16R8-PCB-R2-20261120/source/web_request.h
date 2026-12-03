#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <ctype.h>

// Incremental, bounded HTTP/1.1 parser. No socket waits, chunked requests,
// pipelining or allocation; only the small local controller API is supported.
class WebRequest {
 public:
  enum Result { More, Ready, Bad, TooLarge };
  bool post = false;
  char path[40] = {}, host[64] = {}, origin[80] = {}, token[40] = {};
  char cookie[192] = {};
  char body[4096] = {};
  Result feed(char c) {
    if (result_ != More) return result_;
    if (inBody_) {
      if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126)
        return result_ = Bad;
      body[bodyUsed_++] = c;
      if (bodyUsed_ == contentLength_) result_ = Ready;
      return result_;
    }
    if (++headerBytes_ > 2048) return result_ = TooLarge;
    if (cr_) {
      if (c != '\n') return result_ = Bad;
      cr_ = false;
      line_[lineUsed_] = 0;
      if (!parseLine()) return result_ = Bad;
      lineUsed_ = 0;
      return result_;
    }
    if (c == '\r') { cr_ = true; return More; }
    if ((static_cast<unsigned char>(c) < 32 && c != '\t') ||
        static_cast<unsigned char>(c) > 126) return result_ = Bad;
    if (lineUsed_ >= sizeof(line_) - 1) return result_ = TooLarge;
    line_[lineUsed_++] = c;
    return More;
  }
 private:
  Result result_ = More;
  char line_[256] = {};
  size_t lineUsed_ = 0, headerBytes_ = 0, contentLength_ = 0, bodyUsed_ = 0;
  bool first_ = true, cr_ = false, inBody_ = false;
  bool hasLength_ = false, hasType_ = false, hasOrigin_ = false, hasToken_ = false;
  bool hasCookie_ = false;
  static bool equal(const char *a, const char *b) {
    while (*a && *b) if (tolower(*a++) != tolower(*b++)) return false;
    return *a == *b;
  }
  template<size_t N> bool copy(char (&out)[N], const char *value) {
    if (strlen(value) >= N) return false;
    strcpy(out, value); return true;
  }
  bool parseLine() {
    if (first_) {
      first_ = false;
      char *url;
      if (!strncmp(line_, "GET ", 4)) url = line_ + 4;
      else if (!strncmp(line_, "POST ", 5)) { post = true; url = line_ + 5; }
      else return false;
      char *version = strchr(url, ' ');
      if (!version || strcmp(version, " HTTP/1.1")) return false;
      *version = 0;
      return url[0] == '/' && copy(path, url);
    }
    if (!*line_) {
      if (!*host || (!post && contentLength_) || (post && !hasLength_) ||
          (post && contentLength_ && !hasType_)) return false;
      inBody_ = true;
      if (!contentLength_) result_ = Ready;
      return true;
    }
    if (*line_ == ' ' || *line_ == '\t') return false;
    char *value = strchr(line_, ':');
    if (!value) return false;
    *value++ = 0;
    for (char *p = line_; *p; ++p)
      if (!isalnum(*p) && *p != '-') return false;
    while (*value == ' ' || *value == '\t') ++value;
    char *end = value + strlen(value);
    while (end > value && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    if (equal(line_, "Host")) { if (*host || !*value) return false; return copy(host, value); }
    if (equal(line_, "Origin")) {
      if (hasOrigin_) return false;
      hasOrigin_ = true; return copy(origin, value);
    }
    if (equal(line_, "X-Controller-Token")) {
      if (hasToken_) return false;
      hasToken_ = true; return copy(token, value);
    }
    if (equal(line_, "Cookie")) {
      if (hasCookie_) return false;
      hasCookie_ = true; return copy(cookie, value);
    }
    if (equal(line_, "Transfer-Encoding") || equal(line_, "Expect")) return false;
    if (equal(line_, "Content-Length")) {
      if (hasLength_ || !*value) return false;
      hasLength_ = true;
      for (const char *p = value; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        contentLength_ = contentLength_ * 10 + (*p - '0');
        if (contentLength_ >= sizeof(body)) return false;
      }
    }
    if (equal(line_, "Content-Type")) {
      if (hasType_) return false;
      hasType_ = true;
      const char *type = "application/x-www-form-urlencoded";
      const size_t n = strlen(type);
      if (strncmp(value, type, n) || (value[n] && strcmp(value + n, ";charset=UTF-8") &&
          strcmp(value + n, "; charset=UTF-8"))) return false;
    }
    return true;
  }
};

class WebForm {
 public:
  bool parse(const char *body) {
    count_ = 0;
    if (!*body) return true;
    while (*body) {
      if (count_ == 16) return false;
      const char *end = strchr(body, '&');
      if (!end) end = body + strlen(body);
      const char *eq = static_cast<const char *>(memchr(body, '=', end - body));
      if (!eq || !decode(body, eq, keys_[count_], sizeof(keys_[0])) ||
          !decode(eq + 1, end, (!strcmp(keys_[count_], "layout") || !strcmp(keys_[count_], "order") || !strcmp(keys_[count_], "ids") || !strcmp(keys_[count_], "data")) ? layout_ : values_[count_], (!strcmp(keys_[count_], "layout") || !strcmp(keys_[count_], "order") || !strcmp(keys_[count_], "ids") || !strcmp(keys_[count_], "data")) ? sizeof(layout_) : sizeof(values_[0])) || !keys_[count_][0]) return false;
      for (size_t i = 0; i < count_; ++i)
        if (!strcmp(keys_[i], keys_[count_])) return false;
      if (!strcmp(keys_[count_], "layout") || !strcmp(keys_[count_], "order") || !strcmp(keys_[count_], "ids") || !strcmp(keys_[count_], "data")) {
        for (size_t i=0;i<count_;++i) if (!strcmp(keys_[i],"layout") || !strcmp(keys_[i],"order") || !strcmp(keys_[i],"ids") || !strcmp(keys_[i],"data")) return false;
      }
      ++count_;
      if (!*end) return true;
      body = end + 1;
      if (!*body) return false;
    }
    return true;
  }
  const char *get(const char *key) const {
    for (size_t i = 0; i < count_; ++i) if (!strcmp(keys_[i], key)) return (!strcmp(key, "layout") || !strcmp(key, "order") || !strcmp(key, "ids") || !strcmp(key, "data")) ? layout_ : values_[i];
    return nullptr;
  }
  size_t count() const { return count_; }
  static bool number(const char *p, uint32_t min, uint32_t max, uint32_t &out) {
    if (!p || !*p) return false;
    uint32_t n = 0;
    for (; *p; ++p) {
      if (*p < '0' || *p > '9') return false;
      const unsigned digit = *p - '0';
      if (digit > max || n > (max - digit) / 10) return false;
      n = n * 10 + digit;
    }
    if (n < min) return false;
    out = n; return true;
  }
 private:
  size_t count_ = 0;
  char layout_[3072] = {};
  char keys_[16][24] = {}, values_[16][192] = {};
  static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }
  static bool decode(const char *p, const char *end, char *out, size_t size) {
    size_t n = 0;
    while (p < end) {
      unsigned char c = *p++;
      if (c == '+') c = ' ';
      else if (c == '%') {
        if (end - p < 2 || hex(p[0]) < 0 || hex(p[1]) < 0) return false;
        c = hex(p[0]) * 16 + hex(p[1]); p += 2;
      }
      if (c < 32 || c > 126 || n >= size - 1) return false;
      out[n++] = c;
    }
    out[n] = 0; return true;
  }
};
