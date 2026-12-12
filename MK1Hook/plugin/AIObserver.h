#pragma once

// Read-only telemetry for AI analysis. This module never changes gameplay state
// and never injects player inputs.
namespace AIObserver
{
    void Reset();
    void Tick();
    void RefreshAISelection();
    void OnScriptJump(
        const char* mkoName,
        unsigned int functionHash,
        int a3, int a4, int a5, int a6, int a7, int a8);
}
