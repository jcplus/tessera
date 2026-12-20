// Checksums, PNG, zip, base64 and bundles.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#include "tessera/kernel.hpp"
#include "io/bytes.hpp"
#include "io/deflate.hpp"

namespace tessera::io {

// ---------------------------------------------------------------- checksums
uint32_t crc32(const uint8_t* data, size_t size, uint32_t crc) {
  static uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    init = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 255] ^ (crc >> 8);
  return ~crc;
}

std::string base64(const uint8_t* d, size_t n) {
  static const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((n + 2) / 3 * 4);
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    out += a[v >> 18 & 63];
    out += a[v >> 12 & 63];
    out += i + 1 < n ? a[v >> 6 & 63] : '=';
    out += i + 2 < n ? a[v & 63] : '=';
  }
  return out;
}

std::vector<float> unbase64(const std::string& s) {
  static int8_t table[256];
  static bool init = false;
  if (!init) {
    std::memset(table, -1, sizeof table);
    const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i) table[uint8_t(a[i])] = int8_t(i);
    init = true;
  }
  std::vector<uint8_t> bytes;
  uint32_t acc = 0;
  int bits = 0;
  for (unsigned char c : s) {
    if (table[c] < 0) continue;
    acc = acc << 6 | uint32_t(table[c]);
    bits += 6;
    if (bits >= 8) bits -= 8, bytes.push_back(uint8_t(acc >> bits));
  }
  std::vector<float> out(bytes.size() / 4);
  std::memcpy(out.data(), bytes.data(), out.size() * 4);
  return out;
}


// ---------------------------------------------------------------- png
// Wrap raw DEFLATE in a zlib stream, using stored blocks for incompressible rows.
std::vector<uint8_t> png(int w, int h, int channels, int bits, const std::vector<uint8_t>& pixels) {
  const int bpp = channels * bits / 8;
  std::vector<uint8_t> raw;
  raw.reserve(size_t(h) * (w * bpp + 1));
  for (int y = 0; y < h; ++y) {
    raw.push_back(0);
    raw.insert(raw.end(), pixels.begin() + size_t(y) * w * bpp, pixels.begin() + size_t(y + 1) * w * bpp);
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  auto compressed        = deflate_smaller(raw);
  if (!compressed.empty())
    z.insert(z.end(), compressed.begin(), compressed.end());
  else {
    for (size_t i = 0; i < raw.size() || i == 0; i += 65535) {
      size_t len = std::min<size_t>(65535, raw.size() - i);
      z.push_back(i + len >= raw.size() ? 1 : 0);
      le16(z, uint32_t(len));
      le16(z, uint32_t(~len & 0xFFFF));
      z.insert(z.end(), raw.begin() + i, raw.begin() + i + len);
      if (raw.empty()) break;
    }
  }
  be32(z, adler32(raw.data(), raw.size()));
  std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  auto chunk = [&](const char* type, const std::vector<uint8_t>& body) {
    be32(out, uint32_t(body.size()));
    size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), body.begin(), body.end());
    be32(out, crc32(out.data() + start, out.size() - start));
  };
  std::vector<uint8_t> ihdr;
  be32(ihdr, w);
  be32(ihdr, h);
  ihdr.push_back(uint8_t(bits));
  ihdr.push_back(uint8_t(channels == 1 ? 0 : channels == 2 ? 4 : channels == 3 ? 2 : 6));
  ihdr.insert(ihdr.end(), {0, 0, 0});
  chunk("IHDR", ihdr);
  chunk("IDAT", z);
  chunk("IEND", {});
  return out;
}

// ---------------------------------------------------------------- zip
std::vector<uint8_t> Bundle::zip() const {
  std::vector<uint8_t> out, central;
  for (const auto& [name, data] : files) {
    uint32_t crc = crc32(data.data(), data.size()), offset = uint32_t(out.size());
    auto compressed     = deflate_smaller(data);
    const auto& payload = compressed.empty() ? data : compressed;
    unsigned method     = compressed.empty() ? 0 : 8;
    auto header = [&](std::vector<uint8_t>& o, bool c) {
      le32(o, c ? 0x02014b50 : 0x04034b50);
      if (c) le16(o, 20);
      le16(o, 20), le16(o, 0x0800), le16(o, method), le16(o, 0), le16(o, 0x21);  // UTF-8, 1980-01-01
      le32(o, crc), le32(o, uint32_t(payload.size())), le32(o, uint32_t(data.size()));
      le16(o, uint32_t(name.size())), le16(o, 0);
      if (c) le16(o, 0), le16(o, 0), le16(o, 0), le32(o, 0), le32(o, offset);
      o.insert(o.end(), name.begin(), name.end());
    };
    header(out, false);
    out.insert(out.end(), payload.begin(), payload.end());
    header(central, true);
  }
  uint32_t start = uint32_t(out.size());
  out.insert(out.end(), central.begin(), central.end());
  le32(out, 0x06054b50), le16(out, 0), le16(out, 0);
  le16(out, uint32_t(files.size())), le16(out, uint32_t(files.size()));
  le32(out, uint32_t(central.size())), le32(out, start), le16(out, 0);
  return out;
}

static void make_dirs(const std::string& path) {
  for (size_t i = 1; i <= path.size(); ++i)
    if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
}
static void write_bytes(const std::string& path, const std::vector<uint8_t>& bytes) {
  size_t slash = path.find_last_of('/');
  if (slash != std::string::npos) make_dirs(path.substr(0, slash));
  std::ofstream f(path, std::ios::binary);
  if (!f) throw Error("cannot write " + path);
  f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  f.close();
  if (!f) throw Error("cannot finish writing " + path);
}

static bool same_bytes(const std::string& path, const std::vector<uint8_t>& bytes) {
  struct stat st{};
  if (stat(path.c_str(), &st) || !S_ISREG(st.st_mode) || size_t(st.st_size) != bytes.size()) return false;
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  char block[16384];
  for (size_t i = 0; i < bytes.size(); i += sizeof block) {
    size_t n = std::min(sizeof block, bytes.size() - i);
    if (!in.read(block, n) || std::memcmp(block, bytes.data() + i, n)) return false;
  }
  return true;
}

std::vector<std::string> Bundle::write(const std::string& target, bool as_zip, bool incremental) const {
  std::vector<std::string> skipped;
  if (as_zip) {
    if (incremental) throw Error("incremental export requires a directory");
    write_bytes(target, zip());
    return skipped;
  }
  for (const auto& [name, data] : files) {
    std::string path = target + "/" + name;
    if (incremental && same_bytes(path, data)) skipped.push_back(name);
    else write_bytes(path, data);
  }
  return skipped;
}
std::vector<uint8_t> read_file(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw Error("cannot read " + path);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

}  // namespace tessera::io
