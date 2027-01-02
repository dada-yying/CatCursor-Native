#pragma once
// Downloads and installs a new release: `catcursor --update`. The app runs this as a separate process and reads the
// stages from its standard output, so that a slow download or an open password prompt never holds up the cat.

#include "../src/app_version.h"

#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef CATCURSOR_REPO_URL
#define CATCURSOR_REPO_URL "https://github.com/dada-yying/CatCursor-Native"
#endif

namespace catlinux {

// The Linux version is released separately from the Windows / macOS app (see src/app_version.h for theirs).
inline constexpr const char* kLinuxRepoUrl = CATCURSOR_REPO_URL;
inline constexpr const char* kLinuxReleasesUrl = CATCURSOR_REPO_URL "/releases/latest";

enum class UpdateResult : int {
    Installed = 0,
    Failed = 1,
    UpToDate = 10,
    Offline = 11,     // GitHub could not be reached
    Manual = 12,      // there is a new version, but this copy was not installed by us
    Cancelled = 13    // password prompt dismissed
};

class Updater {
public:
    explicit Updater(std::string exe) : exe_(std::move(exe)) {}

    enum class Kind { Package, Home, Other };

    static Kind kindOf(const std::string& exe, const std::string& home) {
        if (exe == "/usr/bin/catcursor") return Kind::Package;
        if (!home.empty() && exe == home + "/.local/bin/catcursor") return Kind::Home; // install.sh puts it there
        return Kind::Other;
    }

    // Only what a release of ours can be called: this ends up in file names and addresses.
    static bool validTag(const std::string& tag) {
        int dots = 0;
        if (tag.size() < 6 || tag.size() > 20 || tag[0] != 'v') return false;
        for (size_t i = 1; i < tag.size(); ++i) {
            if (tag[i] == '.') {
                ++dots;
                if (!isdigit(static_cast<unsigned char>(tag[i - 1])) || i + 1 == tag.size()) return false;
            } else if (!isdigit(static_cast<unsigned char>(tag[i]))) {
                return false;
            }
        }
        return dots == 2;
    }

    // The checksum a SHA256SUMS file gives for `name`, or "".
    static std::string checksumFor(const std::string& sums, const std::string& name) {
        std::istringstream in(sums);
        std::string hash, file;
        while (in >> hash >> file) {
            if (file == name || file == "*" + name) return hash.size() == 64 ? hash : std::string();
        }
        return {};
    }

    UpdateResult run() {
        signal(SIGPIPE, SIG_IGN); // the cat may quit while we work
        UpdateResult r = work();
        say(r == UpdateResult::Installed ? "installed" : r == UpdateResult::UpToDate ? "up to date"
            : r == UpdateResult::Offline ? "GitHub cannot be reached" : r == UpdateResult::Cancelled ? "cancelled"
            : std::string(r == UpdateResult::Manual ? "install it by hand: " : "failed, see ") + kLinuxReleasesUrl);
        return r;
    }

private:
    UpdateResult work() {
        // The address of the latest release redirects to its page, which has the version in its name.
        std::string url;
        int rc = exec(curl({"-m", "15", "-o", "/dev/null", "-w", "%{redirect_url}", kLinuxReleasesUrl}), &url);
        if (rc == 127) { // no curl: not every Ubuntu has it, but the desktop comes with wget
            haveCurl_ = false;
            exec({"wget", "-S", "--spider", "--tries=1", "--timeout=15", "--max-redirect=0", kLinuxReleasesUrl}, &url, STDERR_FILENO);
        } else if (rc != 0) {
            return UpdateResult::Offline;
        }
        std::string tag = cat::extractTagFromReleaseUrl(url);
        if (!validTag(tag)) return UpdateResult::Offline;
        if (cat::compareSemVer(cat::kAppVersion, tag) >= 0) return UpdateResult::UpToDate;
        say("found " + tag);

        const char* h = getenv("HOME");
        Kind kind = kindOf(exe_, h ? h : "");
#if defined(__x86_64__)
        const std::string arch = "amd64";
#else
        const std::string arch;
#endif
        if (kind == Kind::Other || arch.empty()) return UpdateResult::Manual;
        if (kind == Kind::Package && (access("/usr/bin/pkexec", X_OK) != 0 || access("/usr/bin/apt-get", X_OK) != 0))
            return UpdateResult::Manual;

        char tmp[] = "/tmp/catcursor-update-XXXXXX"; // readable by us (and root) only
        if (!mkdtemp(tmp)) return fail("cannot create a temporary directory");
        UpdateResult r = install(tag, kind, arch, tmp);
        std::error_code ec;
        std::filesystem::remove_all(tmp, ec);
        return r;
    }

    static void say(const std::string& line) {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
    }

    static UpdateResult fail(const std::string& why) {
        std::fprintf(stderr, "catcursor: update failed: %s\n", why.c_str());
        return UpdateResult::Failed;
    }

    static std::vector<std::string> curl(std::vector<std::string> more) {
        std::vector<std::string> a{"curl", "-sS", "-f", "--connect-timeout", "10", "-A", "CatCursor-Updater/1.0"};
        if (std::string(kLinuxRepoUrl).rfind("https:", 0) == 0) a.insert(a.end(), {"--proto", "=https"}); // redirects too
        a.insert(a.end(), more.begin(), more.end());
        return a;
    }

    // Runs a program without a shell. Its output (or what it writes to `from`) goes to `out`, or to standard error.
    static int exec(const std::vector<std::string>& args, std::string* out = nullptr, int from = STDOUT_FILENO) {
        int p[2] = {-1, -1};
        if (out && pipe2(p, O_CLOEXEC) != 0) return -1;
        pid_t pid = fork();
        if (pid == 0) {
            int null = ::open("/dev/null", O_RDONLY);
            dup2(null, STDIN_FILENO);
            dup2(STDERR_FILENO, STDOUT_FILENO);
            if (out) dup2(p[1], from);
            std::vector<char*> av;
            for (const auto& a : args) av.push_back(const_cast<char*>(a.c_str()));
            av.push_back(nullptr);
            execvp(av[0], av.data());
            _exit(127);
        }
        if (out) {
            ::close(p[1]);
            char buf[4096];
            for (ssize_t n; (n = read(p[0], buf, sizeof(buf))) > 0;) out->append(buf, static_cast<size_t>(n));
            ::close(p[0]);
        }
        int st = 0;
        if (pid < 0 || waitpid(pid, &st, 0) != pid) return -1;
        return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }

    bool download(const std::string& url, const std::string& to) const {
        if (!haveCurl_) return exec({"wget", "-q", "--tries=3", "--timeout=60", "-O", to, url}) == 0;
        return exec(curl({"-L", "--retry", "2", "-m", "600", "--max-filesize", "104857600", "-o", to, url})) == 0;
    }

    UpdateResult install(const std::string& tag, Kind kind, const std::string& arch, const std::string& dir) {
        const std::string version = tag.substr(1), base = std::string(kLinuxRepoUrl) + "/releases/download/" + tag + "/";
        const std::string name = kind == Kind::Package ? "catcursor_" + version + "_" + arch + ".deb"
                                                       : "CatCursor-Linux-" + arch + ".tar.gz";
        const std::string file = dir + "/" + name;
        if (!download(base + "SHA256SUMS", dir + "/SHA256SUMS") || !download(base + name, file)) return fail("download");
        std::ifstream f(dir + "/SHA256SUMS");
        std::string sums((std::istreambuf_iterator<char>(f)), {}), have;
        std::string want = checksumFor(sums, name);
        if (want.empty() || exec({"sha256sum", file}, &have) != 0 || have.substr(0, 64) != want) return fail("checksum");

        if (kind == Kind::Package) {
            say("password");
            // 126 = the prompt was dismissed; 127 = not allowed, or nobody there to ask
            int r = exec({"/usr/bin/pkexec", "/usr/bin/apt-get", "install", "-y", "-o", "DPkg::Lock::Timeout=120", file});
            if (r == 126) return UpdateResult::Cancelled;
            if (r != 0) return fail("apt-get, exit code " + std::to_string(r));
        } else {
            if (exec({"tar", "-C", dir, "--no-same-owner", "-xzf", file}) != 0) return fail("unpacking");
            if (exec({"bash", dir + "/CatCursor-Linux/install.sh"}) != 0) return fail("install.sh");
        }
        std::string now;
        if (exec({exe_, "--version"}, &now) != 0 || now != version + "\n") return fail("the new version does not run");
        return UpdateResult::Installed;
    }

    std::string exe_;
    bool haveCurl_ = true;
};

} // namespace catlinux
