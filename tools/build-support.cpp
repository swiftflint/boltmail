// Standalone build helper. Never linked into the desktop or included in a package.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include "../native/sound_bank.h"

namespace fs = std::filesystem;
constexpr std::uintmax_t bundle_limit = 10'000'000;

static bool private_name(const fs::path& path) {
    auto name = path.filename().u8string();
    for (char& ch : name) if ('A' <= ch && ch <= 'Z') ch += 'a' - 'A';
    const auto ext = fs::u8path(name).extension();
    if (name == ".env" || name.rfind(".env.", 0) == 0 || name == "__pycache__" ||
        ext == ".pem" || ext == ".key" || ext == ".p8" || ext == ".p12" || ext == ".pfx") return true;
    return ext == ".json" && (name.rfind("client_secret",0) == 0 ||
           name.rfind("credentials",0) == 0 || name.rfind("token",0) == 0);
}

static void stage(const fs::path& target) {
    if (fs::is_symlink(target)) throw std::runtime_error("Refusing to stage through a link");
    fs::create_directories(target);
    if (!fs::is_directory(target) || !fs::is_empty(target))
        throw std::runtime_error("Use an empty staging directory");
    const auto dest = fs::canonical(target);
    for (auto name : {"package.blood", "package.lock", "assets", "src", "native"}) {
        const auto status = fs::symlink_status(name);
        if (fs::is_regular_file(status)) {
            fs::copy_file(name, dest/name);
            continue;
        }
        if (!fs::is_directory(status)) throw std::runtime_error("Expected regular package sources");
        auto relative = dest.lexically_relative(fs::canonical(name));
        if (!relative.empty() && *relative.begin() != "..")
            throw std::runtime_error("Cannot stage inside a source directory");
        fs::create_directory(dest/name);
        for (fs::recursive_directory_iterator it(name), end; it != end; ++it) {
            const auto& file = it->path();
            if (private_name(file)) {
                it.disable_recursion_pending();
                continue;
            }
            const auto type = it->symlink_status();
            if (fs::is_directory(type)) fs::create_directory(dest/file);
            else if (fs::is_regular_file(type)) fs::copy_file(file, dest/file);
            else throw std::runtime_error("Unsupported source file or link");
        }
    }
}

static void check_size(const fs::path& app) {
    std::uintmax_t size = 0;
    auto count = [&size](const fs::path& item) {
        const auto type = fs::symlink_status(item);
        if (fs::is_directory(type)) return;
        if (!fs::is_regular_file(type)) throw std::runtime_error("Unexpected packaged file or link");
        const auto n = fs::file_size(item);
        if (n > bundle_limit - size) throw std::runtime_error("Package exceeds 10,000,000 bytes");
        size += n;
    };
    count(app);
    if (fs::is_directory(app))
        for (const auto& item : fs::recursive_directory_iterator(app)) count(item.path());
    if (!size) throw std::runtime_error("Empty app package");
    std::cout << "Boltmail bundle uses " << size << " of " << bundle_limit << " bytes.\n";
}

// Notification Center needs WAV files. Copy these cues straight out of the
// checked-in stereo bank, using the same metadata as the in-app mixer.
static void export_cue(const fs::path& dest, unsigned id) {
    const auto& clip = clips[id];
    const uint32_t length = clip.frames * 4u;
    if (!length || clip.offset + length > BM_AUDIO_CREDITS)
        throw std::runtime_error("Invalid notification audio range");
    std::string pcm(length, '\0');
    std::ifstream input("assets/interactions.pcm", std::ios::binary);
    input.exceptions(std::ios::badbit | std::ios::failbit);
    input.seekg(clip.offset);
    input.read(pcm.data(), length);
    std::ofstream out(dest, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    auto le = [&out](uint32_t value, unsigned bytes=4) {
        for (unsigned i=0; i<bytes; ++i) out.put(static_cast<char>((value >> (8*i)) & 255));
    };
    out << "RIFF"; le(36+length);
    out << "WAVEfmt "; le(16); le(1,2); le(2,2);
    le(BM_SOUND_RATE); le(BM_SOUND_RATE*4); le(4,2); le(16,2);
    out << "data"; le(length);
    out.write(pcm.data(), length);
    out.close();
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc != 3) throw std::runtime_error("Expected an operation and a path");
        const fs::path action(argv[1]), target(argv[2]);
        if (action == "--stage") stage(target);
        else if (action == "--check-size") check_size(target);
        else if (action == "--notifications") {
            fs::create_directories(target);
            export_cue(target/"arrival.wav", BM_SOUND_INBOX);
            export_cue(target/"reminder.wav", BM_SOUND_EVENT);
        } else throw std::runtime_error("Unsupported packaging operation");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Boltmail packaging failed. " << e.what() << '\n';
        return 1;
    }
}
