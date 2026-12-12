#pragma once

#include <string>
#include <vector>

// One glass on the board, mirrored from the Lua mod status lines glass_<n>.
struct GlassEntry {
    int index = -1;
    std::string label;
    int alcohol = -1;
    int finalAlcohol = -1;
    int result = -1;
    bool opened = false;
    bool known = false;
    std::string drink;
};

struct TrainerStatus {
    bool connected = false;
    int playerCur = -1;
    int playerMax = -1;
    int famCur = -1;
    int famMax = -1;
    bool playerBusted = false;
    bool famBusted = false;
    int coins = -1;
    int lpCur = -1;
    int lpMax = -1;
    int level = -1;
    int roundNo = -1;
    int playerDrinkLevel = -1;
    int famDrinkLevel = -1;
    bool neverBust = false;
    bool sober = false;
    bool esp = false;
    bool coinLock = false;
    std::string hand;
    std::string glasses;
    int glassCount = -1;
    std::vector<GlassEntry> glassList;
};

namespace ipc {
    const std::string& BaseDir();
    const TrainerStatus& GetStatus();
    void Refresh();
    void SendCommand(const std::string& command);
    void Log(const char* format, ...);
}
