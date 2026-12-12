#include "overlay.h"

#include "ipc.h"

#include <imgui.h>

#include <string>

namespace {

bool g_visible = true;
int g_alcoholValue = 117;
int g_levelValue = 10;
int g_glassIndex = 1;
int g_glassValue = 0;
bool g_accumulate = false;
bool g_simulateDrink = false;

constexpr int kGlassAlcoholMax = 999;

void ApplyStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.WindowPadding = ImVec2(12.0f, 10.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(0.09f, 0.09f, 0.11f, 0.94f);
    colors[ImGuiCol_Border] = ImVec4(0.28f, 0.28f, 0.33f, 1.0f);
    colors[ImGuiCol_Text] = ImVec4(0.91f, 0.91f, 0.94f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.55f, 0.60f, 1.0f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.88f, 0.27f, 0.48f, 1.0f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.16f, 0.20f, 1.0f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.24f, 0.24f, 0.29f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.30f, 0.30f, 0.36f, 1.0f);
    colors[ImGuiCol_Button] = ImVec4(0.18f, 0.18f, 0.22f, 1.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.28f, 0.28f, 0.34f, 1.0f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.35f, 0.35f, 0.42f, 1.0f);
    colors[ImGuiCol_Header] = ImVec4(0.20f, 0.20f, 0.25f, 1.0f);
    colors[ImGuiCol_Separator] = ImVec4(0.28f, 0.28f, 0.33f, 1.0f);
}

bool ToggleCheckbox(const char* label, bool current, const char* command) {
    bool value = current;
    if (ImGui::Checkbox(label, &value)) {
        ipc::SendCommand(std::string("setstate ") + command + (value ? " 1" : " 0"));
    }
    return value;
}

}  // namespace

namespace overlay {

void Initialize() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.MouseDrawCursor = true;

    ImFontConfig fontConfig{};
    fontConfig.OversampleH = 2;
    fontConfig.OversampleV = 2;
    fontConfig.PixelSnapH = false;

    static ImVector<ImWchar> glyphRanges;
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesChineseFull());
    builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    builder.AddText("·●○—…“”‘’、。！？：；（）【】");
    builder.BuildRanges(&glyphRanges);

    const char* fontPath = "C:\\Windows\\Fonts\\simhei.ttf";
    ImFont* font = io.Fonts->AddFontFromFileTTF(
        fontPath, 16.0f, &fontConfig, glyphRanges.Data);
    if (!font) {
        io.Fonts->AddFontDefault();
        ipc::Log("[overlay] font load failed: %s", fontPath);
    }

    ApplyStyle();
}

void Toggle() {
    g_visible = !g_visible;
}

bool Visible() {
    return g_visible;
}

void Render() {
    const TrainerStatus& status = ipc::GetStatus();

    ImGui::SetNextWindowPos(ImVec2(30.0f, 80.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(400.0f, 720.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.94f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar
        | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoScrollbar;

    ImGui::Begin("GoddessTrainer", nullptr, flags);

    ImGui::TextUnformatted("酒鬼女神的酒诡 · 修改器");
    ImGui::SameLine();
    if (status.connected) {
        ImGui::TextColored(ImVec4(0.37f, 0.75f, 0.56f, 1.0f), "● 已连接");
    } else {
        ImGui::TextColored(ImVec4(0.60f, 0.60f, 0.65f, 1.0f), "● 未连接");
    }

    ImGui::Separator();

    if (status.connected) {
        if (status.playerBusted) {
            ImGui::TextColored(ImVec4(0.88f, 0.35f, 0.35f, 1.0f),
                               "玩家醉度：%d / %d  Lv %d（已醉倒）",
                               status.playerCur, status.playerMax, status.playerDrinkLevel);
        } else {
            ImGui::Text("玩家醉度：%d / %d  Lv %d",
                        status.playerCur, status.playerMax, status.playerDrinkLevel);
        }
        if (status.famBusted) {
            ImGui::TextColored(ImVec4(0.88f, 0.35f, 0.35f, 1.0f),
                               "恶魔醉度：%d / %d  Lv %d（已醉倒）",
                               status.famCur, status.famMax, status.famDrinkLevel);
        } else {
            ImGui::Text("恶魔醉度：%d / %d  Lv %d",
                        status.famCur, status.famMax, status.famDrinkLevel);
        }
        ImGui::Text("金币 %d · 生命 %d / %d · 等级 %d · 回合 %d",
                    status.coins, status.lpCur, status.lpMax, status.level, status.roundNo);
    } else {
        ImGui::TextDisabled("等待游戏内模组写入状态...");
    }

    ImGui::Separator();
    ImGui::BeginDisabled(!status.connected);

    ToggleCheckbox("玩家永不醉倒（酒量上限 9999）", status.neverBust, "neverBust");
    ToggleCheckbox("玩家保持清醒（醉度清零）", status.sober, "sober");
    ToggleCheckbox("酒杯 / 手牌透视", status.esp, "esp");
    ToggleCheckbox("硬币锁定（低于 999 自动补满）", status.coinLock, "coinLock");

    ImGui::Separator();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.88f, 0.27f, 0.48f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.78f, 0.23f, 0.43f, 1.0f));
    if (ImGui::Button("恶魔立即醉倒", ImVec2(172.0f, 34.0f))) {
        ipc::SendCommand("action famBust");
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button("恶魔醉度拉满", ImVec2(172.0f, 34.0f))) {
        ipc::SendCommand("action famFill");
    }

    if (ImGui::Button("金币 +1000", ImVec2(172.0f, 32.0f))) {
        ipc::SendCommand("action coins");
    }
    ImGui::SameLine();
    if (ImGui::Button("生命 +1", ImVec2(172.0f, 32.0f))) {
        ipc::SendCommand("action lp");
    }

    if (ImGui::Button("关闭全部功能", ImVec2(368.0f, 32.0f))) {
        ipc::SendCommand("action disableAll");
    }

    ImGui::Separator();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::InputInt("醉度", &g_alcoholValue, 0, 0);
    if (g_alcoholValue < 0) {
        g_alcoholValue = 0;
    }
    if (g_alcoholValue > 666) {
        g_alcoholValue = 666;
    }
    ImGui::SameLine();
    ImGui::Checkbox("累加", &g_accumulate);

    ImGui::TextDisabled("快捷");
    ImGui::SameLine();
    if (ImGui::SmallButton("10")) g_alcoholValue = 10;
    ImGui::SameLine();
    if (ImGui::SmallButton("50")) g_alcoholValue = 50;
    ImGui::SameLine();
    if (ImGui::SmallButton("100")) g_alcoholValue = 100;
    ImGui::SameLine();
    if (ImGui::SmallButton("500")) g_alcoholValue = 500;

    ImGui::Checkbox("模拟真实饮用（计入经验/等级）", &g_simulateDrink);

    auto sendAlcohol = [](const char* who) {
        std::string command;
        if (g_simulateDrink) {
            command = std::string("action ") + who + "Drink "
                + std::to_string(g_alcoholValue);
        } else {
            command = std::string("action ") + who + "Alcohol"
                + (g_accumulate ? "Add " : " ") + std::to_string(g_alcoholValue);
        }
        ipc::SendCommand(command);
    };
    if (ImGui::Button("恶魔醉度", ImVec2(110.0f, 28.0f))) {
        sendAlcohol("fam");
    }
    ImGui::SameLine();
    if (ImGui::Button("玩家醉度", ImVec2(110.0f, 28.0f))) {
        sendAlcohol("player");
    }

    ImGui::SetNextItemWidth(90.0f);
    ImGui::InputInt("等级", &g_levelValue, 0, 0);
    if (g_levelValue < 0) {
        g_levelValue = 0;
    }
    if (g_levelValue > 999) {
        g_levelValue = 999;
    }
    ImGui::SameLine();
    if (ImGui::Button("恶魔等级", ImVec2(110.0f, 28.0f))) {
        ipc::SendCommand("action famLevel " + std::to_string(g_levelValue));
    }
    ImGui::SameLine();
    if (ImGui::Button("玩家等级", ImVec2(110.0f, 28.0f))) {
        ipc::SendCommand("action playerLevel " + std::to_string(g_levelValue));
    }

    ImGui::Separator();
    ImGui::TextUnformatted("酒杯度数（对局内）");

    const bool hasGlasses = status.glassCount > 0
        && static_cast<int>(status.glassList.size()) == status.glassCount;

    ImGui::SetNextItemWidth(70.0f);
    ImGui::InputInt("序号", &g_glassIndex, 0, 0);
    if (g_glassIndex < 1) {
        g_glassIndex = 1;
    }
    if (hasGlasses && g_glassIndex > static_cast<int>(status.glassList.size())) {
        g_glassIndex = static_cast<int>(status.glassList.size());
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::InputInt("度数", &g_glassValue, 0, 0);
    if (g_glassValue < 0) {
        g_glassValue = 0;
    }
    if (g_glassValue > kGlassAlcoholMax) {
        g_glassValue = kGlassAlcoholMax;
    }

    auto sendGlass = [&status](const char* suffix) {
        if (status.glassCount <= 0 || status.glassList.empty()) {
            ipc::Log("[UI] glass command ignored: no glasses on board");
            return;
        }
        int index = g_glassIndex;
        if (index < 1) {
            index = 1;
        }
        if (index > static_cast<int>(status.glassList.size())) {
            index = static_cast<int>(status.glassList.size());
        }
        ipc::SendCommand(std::string("action glassAlcohol") + suffix + " "
            + std::to_string(index) + " " + std::to_string(g_glassValue));
    };
    if (ImGui::Button("设置", ImVec2(78.0f, 26.0f))) {
        sendGlass("");
    }
    ImGui::SameLine();
    if (ImGui::Button("累加", ImVec2(78.0f, 26.0f))) {
        sendGlass("Add");
    }
    ImGui::SameLine();
    if (ImGui::Button("还原", ImVec2(78.0f, 26.0f))) {
        sendGlass("Reset");
    }
    if (hasGlasses) {
        for (const GlassEntry& glass : status.glassList) {
            ImGui::TextDisabled("%d %s alc=%d final=%d result=%d%s",
                glass.index, glass.label.c_str(), glass.alcohol,
                glass.finalAlcohol, glass.result, glass.known ? "" : " 未揭示");
        }
    } else {
        ImGui::TextDisabled("回合内放置酒杯后显示列表；序号 = 桌上从左到右");
    }

    ImGui::EndDisabled();

    ImGui::Separator();
    if (status.connected) {
        ImGui::TextDisabled("手牌：%s", status.hand.c_str());
        ImGui::TextDisabled("酒杯：%s", status.glasses.c_str());
    }
    ImGui::TextDisabled("INSERT 显隐 · 拖动窗口移动");

    ImGui::End();
}

}  // namespace overlay
