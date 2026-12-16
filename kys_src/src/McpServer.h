#pragma once
// adv_kys: MCP stdio server is disabled on the microcontroller build.
#include <string>

class RunNode;
union SDL_Event;

class McpServer
{
public:
    static McpServer& instance()
    {
        static McpServer m;
        return m;
    }
    bool start() { return true; }
    bool enabled() const { return false; }
    void pump(RunNode*, bool) {}
    bool takeEvent(SDL_Event&) { return false; }
    void captureFrame() {}
};
