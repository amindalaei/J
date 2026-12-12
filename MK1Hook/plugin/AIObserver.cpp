#include "AIObserver.h"
#include "Hooks.h"
#include "..\\gui\\log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    constexpr unsigned int SAMPLE_EVERY_TICKS = 6;
    constexpr unsigned int LOG_EVERY_SAMPLES = 5;
    constexpr size_t MAX_TRACKED_AI_FUNCTIONS = 256;

    struct FunctionStat
    {
        char scriptName[96] = {};
        unsigned int functionHash = 0;
        unsigned long long hits = 0;
        bool used = false;
    };

    unsigned long long g_tick = 0;
    unsigned long long g_samples = 0;
    unsigned long long g_aiJumpEvents = 0;
    unsigned int g_uniqueAIFunctions = 0;
    bool g_hasPrevious = false;
    int g_p1ScriptId = -1;
    int g_p1Level = -1;
    int g_p2ScriptId = -1;
    int g_p2Level = -1;
    FVector g_previousP1(0.0f, 0.0f, 0.0f);
    FVector g_previousP2(0.0f, 0.0f, 0.0f);
    FunctionStat g_functionStats[MAX_TRACKED_AI_FUNCTIONS] = {};

    bool IsAIAssetName(const char* name)
    {
        if (!name)
            return false;

        // Accept either a bare asset name or a path ending in one of these files.
        const char* baseName = name;
        if (const char* slash = std::strrchr(baseName, '/'))
            baseName = slash + 1;
        if (const char* backslash = std::strrchr(baseName, '\\'))
            baseName = backslash + 1;

        return std::strcmp(baseName, "AINormal.mko") == 0 ||
            std::strcmp(baseName, "AI.mko") == 0;
    }

    bool IsPowerOfTwo(unsigned long long value)
    {
        return value != 0 && (value & (value - 1)) == 0;
    }

    void ReadScriptSelection(PLAYER_NUM player, int& scriptId, int& level)
    {
        scriptId = -1;
        level = -1;

        CharacterDefinitionV2* definition = GetCharacterDefinition(player);
        if (!definition)
            return;

        scriptId = definition->GetAIDroneScript();
        level = definition->GetAIDroneLevel();
    }
}

void AIObserver::Reset()
{
    g_tick = 0;
    g_samples = 0;
    g_aiJumpEvents = 0;
    g_uniqueAIFunctions = 0;
    g_hasPrevious = false;
    g_p1ScriptId = -1;
    g_p1Level = -1;
    g_p2ScriptId = -1;
    g_p2Level = -1;
    g_previousP1 = FVector(0.0f, 0.0f, 0.0f);
    g_previousP2 = FVector(0.0f, 0.0f, 0.0f);
    std::memset(g_functionStats, 0, sizeof(g_functionStats));
    eLog::Message("AIObserver", "Fight telemetry reset; read-only mode enabled.");
}

void AIObserver::RefreshAISelection()
{
    // GetCharacterDefinition relies on the live game-info/team objects.
    if (!GetGameInfo())
    {
        g_p1ScriptId = g_p1Level = -1;
        g_p2ScriptId = g_p2Level = -1;
        return;
    }

    ReadScriptSelection(PLAYER1, g_p1ScriptId, g_p1Level);
    ReadScriptSelection(PLAYER2, g_p2ScriptId, g_p2Level);
}

void AIObserver::OnScriptJump(
    const char* mkoName,
    unsigned int functionHash,
    int a3, int a4, int a5, int a6, int a7, int a8)
{
    // Script ID 4 is AINormal.mko in this MK1Hook source tree.
    const bool p1IsAINormal = (g_p1ScriptId == 4);
    const bool p2IsAINormal = (g_p2ScriptId == 4);
    if (!p1IsAINormal && !p2IsAINormal)
        return;

    if (!IsAIAssetName(mkoName))
        return;

    ++g_aiJumpEvents;

    FunctionStat* stat = nullptr;
    FunctionStat* freeSlot = nullptr;
    for (size_t i = 0; i < MAX_TRACKED_AI_FUNCTIONS; ++i)
    {
        FunctionStat& candidate = g_functionStats[i];
        if (!candidate.used)
        {
            if (!freeSlot)
                freeSlot = &candidate;
            continue;
        }

        if (candidate.functionHash == functionHash &&
            std::strcmp(candidate.scriptName, mkoName) == 0)
        {
            stat = &candidate;
            break;
        }
    }

    if (!stat && freeSlot)
    {
        stat = freeSlot;
        stat->used = true;
        stat->functionHash = functionHash;
        std::snprintf(stat->scriptName, sizeof(stat->scriptName), "%s", mkoName);
        ++g_uniqueAIFunctions;
    }

    if (stat)
    {
        ++stat->hits;
        // Log first occurrence and powers of two to keep the log bounded while
        // retaining a useful frequency signal for each VM function.
        if (stat->hits == 1 || IsPowerOfTwo(stat->hits))
        {
            eLog::Message(
                "AINormalTrace",
                "script=%s,hash=0x%08X,hits=%llu,P1=(id:%d,level:%d),P2=(id:%d,level:%d),args=(%d,%d,%d,%d,%d,%d)",
                mkoName,
                functionHash,
                stat->hits,
                g_p1ScriptId, g_p1Level,
                g_p2ScriptId, g_p2Level,
                a3, a4, a5, a6, a7, a8);
        }
    }

    if ((g_aiJumpEvents % 1024) == 0)
    {
        eLog::Message(
            "AINormalTrace",
            "summary=AI-script-jumps:%llu,unique-functions:%u,P1-AINormal:%d,P2-AINormal:%d",
            g_aiJumpEvents,
            g_uniqueAIFunctions,
            p1IsAINormal ? 1 : 0,
            p2IsAINormal ? 1 : 0);
    }
}

void AIObserver::Tick()
{
    ++g_tick;
    if ((g_tick % SAMPLE_EVERY_TICKS) != 0)
        return;

    RefreshAISelection();

    // Only sample during a live fight when both actor objects are available.
    MKCharacterActor* p1Actor = GetObjActor(PLAYER1);
    MKCharacterActor* p2Actor = GetObjActor(PLAYER2);
    if (!p1Actor || !p2Actor)
    {
        g_hasPrevious = false;
        return;
    }

    FVector p1(0.0f, 0.0f, 0.0f);
    FVector p2(0.0f, 0.0f, 0.0f);
    if (!p1Actor->TryGetPos(&p1) || !p2Actor->TryGetPos(&p2))
    {
        g_hasPrevious = false;
        return;
    }

    ++g_samples;
    const float dx = p2.X - p1.X;
    const float dy = p2.Y - p1.Y;
    const float dz = p2.Z - p1.Z;
    const float planarDistance = std::sqrt(dx * dx + dy * dy);

    float p1Vx = 0.0f, p1Vy = 0.0f, p1Vz = 0.0f;
    float p2Vx = 0.0f, p2Vy = 0.0f, p2Vz = 0.0f;
    if (g_hasPrevious)
    {
        const float invSampleTicks = 1.0f / static_cast<float>(SAMPLE_EVERY_TICKS);
        p1Vx = (p1.X - g_previousP1.X) * invSampleTicks;
        p1Vy = (p1.Y - g_previousP1.Y) * invSampleTicks;
        p1Vz = (p1.Z - g_previousP1.Z) * invSampleTicks;
        p2Vx = (p2.X - g_previousP2.X) * invSampleTicks;
        p2Vy = (p2.Y - g_previousP2.Y) * invSampleTicks;
        p2Vz = (p2.Z - g_previousP2.Z) * invSampleTicks;
    }

    g_previousP1 = p1;
    g_previousP2 = p2;
    g_hasPrevious = true;

    // Keep disk logging light: one line about every 30 game ticks.
    if ((g_samples % LOG_EVERY_SAMPLES) == 0)
    {
        eLog::Message(
            "AIObserver",
            "tick=%llu,distXY=%.2f,delta=(%.2f,%.2f,%.2f),P1=(%.2f,%.2f,%.2f),P1v=(%.2f,%.2f,%.2f),P2=(%.2f,%.2f,%.2f),P2v=(%.2f,%.2f,%.2f),AIIDs=(%d,%d),AILevels=(%d,%d)",
            g_tick,
            planarDistance,
            dx, dy, dz,
            p1.X, p1.Y, p1.Z,
            p1Vx, p1Vy, p1Vz,
            p2.X, p2.Y, p2.Z,
            p2Vx, p2Vy, p2Vz,
            g_p1ScriptId, g_p2ScriptId,
            g_p1Level, g_p2Level);
    }
}
