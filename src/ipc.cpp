#include "ipc.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string g_baseDir;
TrainerStatus g_status;
ULONGLONG g_lastRefresh = 0;

std::string MakePath(const std::string& name) {
    return g_baseDir + "\\" + name;
}

bool IsFresh(const std::string& path, ULONGLONG maxAgeMs) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    ULARGE_INTEGER written{};
    written.LowPart = data.ftLastWriteTime.dwLowDateTime;
    written.HighPart = data.ftLastWriteTime.dwHighDateTime;

    FILETIME nowFileTime{};
    GetSystemTimeAsFileTime(&nowFileTime);
    ULARGE_INTEGER now{};
    now.LowPart = nowFileTime.dwLowDateTime;
    now.HighPart = nowFileTime.dwHighDateTime;

    if (now.QuadPart < written.QuadPart) {
        return true;
    }
    const ULONGLONG age100ns = now.QuadPart - written.QuadPart;
    return age100ns <= maxAgeMs * 10000ULL;
}

std::string ReadFile(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return {};
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

long long ReadSeq() {
    std::string text = ReadFile(MakePath("BCSTrainer_seq.txt"));
    if (text.empty()) {
        return 0;
    }
    try {
        return std::stoll(text);
    } catch (...) {
        return 0;
    }
}

int ToInt(const std::string& value, int fallback = -1) {
    if (value.empty()) {
        return fallback;
    }
    try {
        return std::stoi(value);
    } catch (...) {
        return fallback;
    }
}

bool ToBool(const std::string& value) {
    return ToInt(value, 0) != 0;
}

void ParseStatus(const std::string& text) {
    TrainerStatus status{};
    std::istringstream stream(text);
    std::string line;
    std::string last;

    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        last = line;
        const auto pos = line.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, pos);
        const std::string value = line.substr(pos + 1);

        if (key == "player_current") status.playerCur = ToInt(value);
        else if (key == "player_max") status.playerMax = ToInt(value);
        else if (key == "player_busted") status.playerBusted = ToBool(value);
        else if (key == "fam_current") status.famCur = ToInt(value);
        else if (key == "fam_max") status.famMax = ToInt(value);
        else if (key == "fam_busted") status.famBusted = ToBool(value);
        else if (key == "coins") status.coins = ToInt(value);
        else if (key == "lp_current") status.lpCur = ToInt(value);
        else if (key == "lp_max") status.lpMax = ToInt(value);
        else if (key == "player_level") status.level = ToInt(value);
        else if (key == "round") status.roundNo = ToInt(value);
        else if (key == "player_drink_level") status.playerDrinkLevel = ToInt(value);
        else if (key == "fam_drink_level") status.famDrinkLevel = ToInt(value);
        else if (key == "toggle_neverBust") status.neverBust = ToBool(value);
        else if (key == "toggle_sober") status.sober = ToBool(value);
        else if (key == "toggle_esp") status.esp = ToBool(value);
        else if (key == "toggle_coinLock") status.coinLock = ToBool(value);
        else if (key == "hand") status.hand = value;
        else if (key == "glasses") status.glasses = value;
        else if (key == "glass_count") {
            status.glassCount = ToInt(value, 0);
        } else if (key.rfind("glass_", 0) == 0) {
            // Format: index|label|alcohol|final|result|opened|known|drink asset
            std::vector<std::string> fields;
            size_t start = 0;
            while (true) {
                const size_t pos = value.find('|', start);
                if (pos == std::string::npos) {
                    fields.push_back(value.substr(start));
                    break;
                }
                fields.push_back(value.substr(start, pos - start));
                start = pos + 1;
            }
            if (fields.size() >= 8) {
                GlassEntry entry;
                entry.index = ToInt(fields[0]);
                entry.label = fields[1];
                entry.alcohol = ToInt(fields[2]);
                entry.finalAlcohol = ToInt(fields[3]);
                entry.result = ToInt(fields[4]);
                entry.opened = fields[5] == "1";
                entry.known = fields[6] == "1";
                entry.drink = fields[7];
                status.glassList.push_back(entry);
            }
        }
    }

    if (last == "END") {
        status.connected = true;
        g_status = status;
    }
}

}  // namespace

namespace ipc {

const std::string& BaseDir() {
    if (g_baseDir.empty()) {
        char buffer[MAX_PATH]{};
        const DWORD length = GetEnvironmentVariableA("LOCALAPPDATA", buffer, MAX_PATH);
        std::string local = length > 0 && length < MAX_PATH ? buffer : "";
        if (local.empty()) {
            local = "C:\\Users\\Public";
        }
        g_baseDir = local + "\\PUKEY_GODDESS_SHOT_TRICK\\Saved";
    }
    return g_baseDir;
}

void Refresh() {
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastRefresh < 300) {
        return;
    }
    g_lastRefresh = now;

    const std::string path = MakePath("BCSTrainer_status.txt");
    if (!IsFresh(path, 5000)) {
        g_status = TrainerStatus{};
        return;
    }
    ParseStatus(ReadFile(path));
}

const TrainerStatus& GetStatus() {
    Refresh();
    return g_status;
}

void SendCommand(const std::string& command) {
    long long sequence = ReadSeq() + 1;
    for (int attempt = 0; attempt < 100; ++attempt, ++sequence) {
        const std::string path = MakePath("BCSTrainer_cmd_" + std::to_string(sequence) + ".txt");
        HANDLE handle = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr,
                                    CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            continue;
        }
        const std::string payload = command + "\n";
        DWORD written = 0;
        WriteFile(handle, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr);
        CloseHandle(handle);
        Log("[UI] command seq=%lld: %s", sequence, command.c_str());
        return;
    }
    Log("[UI] failed to send command: %s", command.c_str());
}

void Log(const char* format, ...) {
    char message[2048]{};
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    OutputDebugStringA("[GoddessOverlay] ");
    OutputDebugStringA(message);
    OutputDebugStringA("\n");

    const std::string path = MakePath("GoddessOverlay.log");
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "a") == 0 && file) {
        fprintf(file, "[GoddessOverlay] %s\n", message);
        fclose(file);
    }
}

}  // namespace ipc
