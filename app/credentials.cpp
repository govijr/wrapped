// The interactive launcher owns Keychain access. Only the extraction worker
// receives the credential, over its stdin pipe after the user confirms.
#include "app.hpp"
#include <Security/Security.h>
#include <termios.h>

#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mw {
namespace {
CFMutableDictionaryRef query() {
  auto q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
  CFDictionarySetValue(q, kSecAttrService, CFSTR("wrapped.landmark"));
  CFDictionarySetValue(q, kSecAttrAccount, CFSTR("LANDMARK_API_KEY"));
  return q;
}

OSStatus save(const char* key) {
  auto q = query();
  auto bytes = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(key), std::strlen(key));
  CFDictionarySetValue(q, kSecValueData, bytes);
  auto status = SecItemAdd(q, nullptr);
  if (status == errSecDuplicateItem) {
    CFDictionaryRemoveValue(q, kSecValueData);
    auto changes = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(changes, kSecValueData, bytes);
    status = SecItemUpdate(q, changes);
    CFRelease(changes);
  }
  CFRelease(bytes);
  CFRelease(q);
  return status;
}
} // namespace

bool configure_key(std::string& key, bool login) {
  bool persistent = true;
  if (!login) {
    if (auto env = std::getenv("LANDMARK_API_KEY"); env && *env) {
      key = env;
      return true;
    }
    auto q = query();
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    CFTypeRef value = nullptr;
    auto status = SecItemCopyMatching(q, &value);
    CFRelease(q);
    if (status == errSecSuccess) {
      auto data = static_cast<CFDataRef>(value);
      key.assign(reinterpret_cast<const char*>(CFDataGetBytePtr(data)), CFDataGetLength(data));
      CFRelease(value);
      return true;
    }
    if (status != errSecItemNotFound) {
      persistent = false;
    }
  }
  if (!isatty(STDIN_FILENO)) {
    std::fputs("wrapped: use an interactive terminal or set LANDMARK_API_KEY.\n", stderr);
    return false;
  }
  std::fputs("\n  \033[1;93mMac Wrapped\033[0m  ·  Landmark setup\n\n"
             "  Paste a Landmark key with Run extractions access.\n"
             "  https://landmark.landbase.com/docs/guides/access-and-billing/\n"
             "  Text is sent only after review.\n", stderr);
  std::fputs(persistent ? "  The key will be saved in macOS Keychain.\n" :
                          "  Keychain unavailable. The key will only be used for this run.\n", stderr);
  std::fputs(login ? "  Enter cancels.\n\n" : "  Enter skips for this run. Use wrapped --login to set a key later.\n\n", stderr);
  char buf[2048] = {};
  termios original{};
  if (tcgetattr(STDIN_FILENO, &original)) return false;
  auto hidden = original;
  hidden.c_lflag &= ~(ECHO | ECHONL | ISIG | ICANON);
  hidden.c_cc[VMIN] = 1;
  hidden.c_cc[VTIME] = 0;
  if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &hidden)) return false;
  std::fputs("  Landmark API key (hidden)  ", stderr);
  size_t n = 0;
  bool accepted = false;
  char ch;
  while (::read(STDIN_FILENO, &ch, 1) == 1) {
    if (ch == '\n' || ch == '\r') { accepted = true; break; }
    if (ch == 3 || ch == 4 || ch == 27) break;
    if (ch == 127 || ch == 8) { if (n) --n; continue; }
    if (n == sizeof(buf)-1 || ch < 32 || ch > 126) break;
    buf[n++] = ch;
  }
  buf[n] = 0;
  tcsetattr(STDIN_FILENO, TCSAFLUSH, &original);
  if (!accepted) return false;
  std::fputc('\n', stderr);
  if (!*buf) return !login;
  if (std::strlen(buf) == sizeof(buf)-1 || std::strpbrk(buf, " \t\r\n\033")) {
    std::fputs("wrapped: paste only the key, without spaces or formatting.\n", stderr);
    return false;
  }
  auto status = persistent ? save(buf) : errSecSuccess;
  if (status == errSecSuccess) key = buf;
  memset_s(buf, sizeof buf, 0, sizeof buf);
  if (status != errSecSuccess) {
    std::fprintf(stderr, "wrapped: Keychain save failed (%d). No key saved.\n", int(status));
    return false;
  }
  if (persistent) std::fputs("  Saved in Keychain. Authentication occurs on your first approved extraction.\n", stderr);
  if (login && std::getenv("LANDMARK_API_KEY")) std::fputs("  LANDMARK_API_KEY currently overrides the saved key.\n", stderr);
  return true;
}
} // namespace mw
