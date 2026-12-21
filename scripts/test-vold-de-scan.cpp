#include <cassert>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mock {
using userid_t = unsigned;
struct KeyAuthentication {};
struct KeyBuffer {};
struct EncryptionOptions {};
using EncryptionPolicy = int;
const KeyAuthentication kEmptyAuthentication;
const std::string user_key_dir = "memory";
constexpr auto DATA_MNT_POINT = "memory";
std::map<userid_t, EncryptionPolicy> s_de_policies;

enum Type { DT_DIR, DT_REG };
struct Entry {
    Type d_type;
    const char* d_name;
    std::optional<std::string> version = std::nullopt;
};
struct DIR {
    std::vector<Entry> entries;
    size_t cursor = 0;
    bool fail_at_end = false;
    bool closed = false;
};
DIR directory;
std::string events;

DIR* opendir(std::string_view path) {
    assert(path == "memory/de");
    return &directory;
}
Entry* readdir(DIR* d) {
    if (d->cursor < d->entries.size()) return &d->entries[d->cursor++];
    if (d->fail_at_end) errno = EIO;
    return nullptr;
}
int closedir(DIR* d) {
    assert(!d->closed);
    d->closed = true;
    return 0;
}
bool IsDotOrDotDot(const Entry& e) {
    std::string_view name(e.d_name);
    return name == "." || name == "..";
}

struct Log {
    Log& operator<<(std::string_view msg) {
        if (msg == "Version mismatch, expected ") events += ":mismatch;";
        return *this;
    }
    Log& operator<<(userid_t) { return *this; }
};
#define LOG(level) Log{}
#define PLOG(level) Log{}

bool readFileToString(const std::string& name, std::string* out) {
    const auto& entry = directory.entries.at(directory.cursor - 1);
    assert(name == std::string("memory/de/") + entry.d_name + "/version");
    events += entry.d_name;
    if (!entry.version) {
        events += ":read-error;";
        return false;
    }
    *out = *entry.version;
    return true;
}
bool next_stage(const KeyAuthentication&, KeyBuffer*) {
    events += ":next";
    return true;
}
// The pinned prefix ends immediately after the mismatch return, inside retrieveKey.
#include <version.inc>
    return next_stage(auth, key);
}

bool get_data_file_encryption_options(EncryptionOptions*) { return true; }
bool install_storage_key(const char*, const EncryptionOptions&, const KeyBuffer&, EncryptionPolicy* p) {
    events += ":install-stub;";
    *p = 1;
    return true;
}
#include <scan.inc>

void check(const char* label, std::vector<Entry> entries, bool ok, std::string_view expected,
           bool fail_at_end = false) {
    directory = {std::move(entries), 0, fail_at_end};
    events.clear();
    s_de_policies.clear();
    if (load_all_de_keys() != ok || !directory.closed || events != expected) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        std::exit(1);
    }
    std::printf("PASS: %s\n", label);
}
}  // namespace mock

int main() {
    using namespace mock;
    const Entry zero{DT_DIR, "0", "1"}, other{DT_DIR, "10", "x"};
    check("exact version", {zero}, true, "0:next:install-stub;");
    check("read error", {{DT_DIR, "0"}, other}, false, "0:read-error;");
    check("empty version", {{DT_DIR, "0", ""}}, false, "0:mismatch;");
    check("trailing newline", {{DT_DIR, "0", "1\n"}}, false, "0:mismatch;");
    check("trailing NUL", {{DT_DIR, "0", std::string("1\0", 2)}}, false, "0:mismatch;");
    check("secondary mismatch after zero", {zero, other}, false, "0:next:install-stub;10:mismatch;");
    check("secondary mismatch before zero stops scan", {other, zero}, false, "10:mismatch;");
    check("skip dots, files and non-numeric directories",
          {{DT_DIR, "."}, {DT_DIR, ".."}, {DT_REG, "7"}, {DT_DIR, "1x"}, zero}, true,
          "0:next:install-stub;");
    check("clean end", {}, true, "");
    check("directory read error", {}, false, "", true);
}
