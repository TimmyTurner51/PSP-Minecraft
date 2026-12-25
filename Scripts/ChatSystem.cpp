#include "ChatSystem.h"
#include "CraftWorld2.h"
#include "DebugConfig.h"

#include <Aurora/Graphics/RenderManager.h>
#include <Aurora/System/SystemManager.h>
#include <Aurora/Graphics/Effects/WeatherSystem.h>

#include <pspgu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <vector>

// HUD shows a short recent strip; the open chat screen keeps a longer log like Java.
#define CHAT_HISTORY_MAX 40
#define CHAT_HUD_LINES 8
#define CHAT_OPEN_LINES 9
#define CHAT_MAX_CHARS 100
#define CHAT_FADE_AFTER 10.0f
#define CHAT_HUD_HIDE_AFTER 12.0f

ChatSystem::ChatSystem()
{
    open = false;
    cursorBlink = 0.0f;
}

void ChatSystem::AddLine(const std::string& text, float r, float g, float b)
{
    // Measure once when a message arrives. Keep long commands and player names intact.
    Aurora::Graphics::RenderManager* render = Aurora::Graphics::RenderManager::InstancePtr();
    render->SetFontStyle(0.45f, 0xffffffff, 0, 0);
    size_t start = 0;
    while(start < text.size())
    {
        size_t end = text.find('\n', start);
        if(end == std::string::npos) end = text.size();
        std::string part = text.substr(start, end-start);
        if(render->GetTextWidth(part.c_str()) > 312)
        {
            size_t low = 1, high = part.size();
            while(low+1 < high)
            {
                size_t mid = (low+high)/2;
                if(render->GetTextWidth(part.substr(0, mid).c_str()) <= 312) low = mid;
                else high = mid;
            }
            size_t space = part.rfind(' ', low);
            end = start + (space != std::string::npos && space >= low/3 && space > 0 ? space : low);
        }
        Line line;
        line.text = text.substr(start, end-start);
        line.r = r;
        line.g = g;
        line.b = b;
        line.age = 0.0f;
        if(lines.size() >= CHAT_HISTORY_MAX) lines.erase(lines.begin());
        lines.push_back(line);
        start = end;
        if(start < text.size() && (text[start]==' ' || text[start]=='\n')) ++start;
    }
    render->SetDefaultFont();
}

void ChatSystem::Update(float dt)
{
    if(dt < 0.0f)
        dt = 0.0f;
    if(open)
        cursorBlink += dt;
    // Age only drives the closed-HUD fade. History stays until the log caps --
    // opening chat used to find an empty window because lines were erased at 12 s.
    for(size_t i = 0; i < lines.size(); i++)
        lines[i].age += dt;
}

void ChatSystem::Open()
{
    keyboard.begin("",CHAT_MAX_CHARS);
    open = true;
    cursorBlink = 0.0f;
}

void ChatSystem::Close()
{
    keyboard.active=false;
    open = false;
    cursorBlink = 0.0f;
}

void ChatSystem::Cancel()
{
    Close();
}

static void DrawFill(float x0, float y0, float x1, float y1, unsigned int color)
{
    struct ColVert { unsigned int color; float x, y, z; };
    ColVert* v = (ColVert*)sceGuGetMemory(2 * sizeof(ColVert));
    if(v == NULL)
        return;
    v[0].color = color; v[0].x = x0; v[0].y = y0; v[0].z = 0.0f;
    v[1].color = color; v[1].x = x1; v[1].y = y1; v[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
}

void ChatSystem::Draw(Aurora::Graphics::RenderManager* render)
{
    if(!render || (!open && (lines.empty() || lines.back().age >= CHAT_HUD_HIDE_AFTER)))
        return;

    const unsigned state = sceGuGetAllStatus();
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    const int bottom = open ? 120 : 186;
    const int rows = open ? CHAT_OPEN_LINES : CHAT_HUD_LINES;
    // DebugPrint disables blending. Submit all plates before the first glyph.
    sceGuDisable(GU_TEXTURE_2D);
    float opacity[CHAT_OPEN_LINES];
    int count = 0;
    for(int row=0; row<rows && row<(int)lines.size(); ++row)
    {
        const Line& line = lines[lines.size()-1-row];
        if(!open && line.age >= CHAT_HUD_HIDE_AFTER) break;
        float alpha = 1.0f;
        if(!open && line.age > CHAT_FADE_AFTER)
            alpha = (CHAT_HUD_HIDE_AFTER-line.age)/(CHAT_HUD_HIDE_AFTER-CHAT_FADE_AFTER);
        int y = bottom-row*13;
        opacity[count++] = alpha;
        DrawFill(2, y-13, 322, y, GU_COLOR(0,0,0,0.5f*alpha));
    }
    if(open) DrawFill(2, 124, 478, 141, GU_RGBA(0,0,0,164));
    sceGuEnable(GU_TEXTURE_2D);
    for(int row=0; row<count; ++row)
    {
        const Line& line = lines[lines.size()-1-row];
        float alpha = opacity[row];
        int y = bottom-row*13;
        render->SetFontStyle(0.45f, GU_COLOR(line.r,line.g,line.b,alpha),
                             GU_COLOR(0.05f,0.05f,0.05f,alpha), 0);
        render->DebugPrint(6, y, "%s", line.text.c_str());
    }
    if(open)
    {

        render->SetFontStyle(0.45f, 0xffffffff, 0xff202020, 0);
        const char* tail = keyboard.text.c_str();
        while(*tail && render->GetTextWidth(tail)>457) ++tail;
        render->DebugPrint(6, 139, "%s%s", tail, ((int)(cursorBlink*2)&1) ? "" : "_");
        keyboard.draw(render, NULL);
    }
    render->SetDefaultFont();
    sceGuSetAllStatus(state);
}

std::string ChatSystem::Lower(const std::string& s)
{
    std::string out = s;
    for(size_t i = 0; i < out.size(); i++)
        out[i] = (char)tolower((unsigned char)out[i]);
    return out;
}

void ChatSystem::Trim(std::string& s)
{
    size_t start = 0;
    while(start < s.size() && s[start] == ' ')
        start++;
    size_t end = s.size();
    while(end > start && s[end - 1] == ' ')
        end--;
    s = s.substr(start, end - start);
}

void ChatSystem::SetTimeHours(CraftWorld* world, float hours)
{
    while(hours < 0.0f)
        hours += 24.0f;
    while(hours >= 24.0f)
        hours -= 24.0f;
    hours = floorf(hours + 0.5f);
    if(hours >= 24.0f)
        hours = 0.0f;
    world->SetWolrdTime(hours);
    world->SetAllChunksToUpdate();
}

void ChatSystem::SetWeather(CraftWorld* world, int type, float duration)
{
    if(duration < 1.0f)
        duration = 1.0f;
    world->worldWeather->SetWeatherType(type);
    world->worldWeather->SetWeatherDuration(duration);
}

void ChatSystem::RunTypedLine(CraftWorld* world, const std::string& msg)
{
    if(world == NULL || msg.empty())
        return;
    if(msg[0] == '/')
        HandleCommand(world, msg);
    else
        AddLine(std::string("<Steve> ") + msg, 1.0f, 1.0f, 1.0f);
}

void ChatSystem::Input(Aurora::System::SystemManager* sys, CraftWorld* world)
{
    CompactKeyboard::Result result=keyboard.poll(sys);
    if(result==CompactKeyboard::Cancelled) Cancel();
    else if(result==CompactKeyboard::Accepted)
    {
        std::string msg=keyboard.text;
        Close();
        Trim(msg);
        if(!msg.empty()) RunTypedLine(world,msg);
    }
}

bool ChatSystem::HandleCommand(CraftWorld* world, const std::string& raw)
{
    std::string line = raw;
    if(!line.empty() && line[0] == '/')
        line.erase(0, 1);
    Trim(line);
    if(line.empty())
    {
        AddLine("Unknown command. Type /help", 1.0f, 0.3f, 0.3f);
        return false;
    }

    std::vector<std::string> parts;
    std::string cur;
    for(size_t i = 0; i <= line.size(); i++)
    {
        if(i == line.size() || line[i] == ' ')
        {
            if(!cur.empty())
            {
                parts.push_back(cur);
                cur.clear();
            }
        }
        else
            cur += line[i];
    }

    std::string cmd = Lower(parts[0]);

    if(cmd == "help")
    {
        AddLine("/time set <day|noon|night|midnight|sunrise|0-23>", 1.0f, 1.0f, 0.4f);
        AddLine("/time add <hours>   /time query", 1.0f, 1.0f, 0.4f);
        AddLine("/weather <clear|rain|thunder> [seconds]", 1.0f, 1.0f, 0.4f);
        AddLine("/seed", 1.0f, 1.0f, 0.4f);
        AddLine("/give <item> [amount]", 1.0f, 1.0f, 0.4f);
#if MC_DEBUG_MODE
        AddLine("/tp village | /tp spawn | /tp <x> <z> | /tp <x> <y> <z>", 1.0f, 1.0f, 0.4f);
#endif
        return true;
    }

    if(cmd == "give")
    {
        // /give <item> [amount]. Only the self form is implemented -- see the note below on why the
        // selector is accepted and ignored rather than missing.
        if(parts.size() < 2)
        {
            AddLine("Usage: /give [@s] <item> [amount]", 1.0f, 0.3f, 0.3f);
            return false;
        }

        size_t arg = 1;
        // A selector is accepted and discarded: the only player this port can hand an item to is the
        // one holding the PSP, so "@/s", "@s", "@p" and a bare player name all mean the same thing
        // here. Rejecting them would make the command a port-specific special case to remember, and
        // this is a tool meant to be typed without thinking.
        if(!parts[1].empty() && parts[1][0] == '@')
            arg = 2;

        if(parts.size() <= arg)
        {
            AddLine("Usage: /give [@s] <item> [amount]", 1.0f, 0.3f, 0.3f);
            return false;
        }

        // Names with spaces are typed as debug_stick, but if the player quotes them the pieces after
        // the first are still part of the name -- so join everything up to a trailing number.
        std::string itemName = parts[arg];
        int amount = 1;
        bool haveAmount = false;
        for(size_t i = arg + 1; i < parts.size(); i++)
        {
            bool numeric = true;
            for(size_t c = 0; c < parts[i].size(); c++)
            {
                if(isdigit((unsigned char)parts[i][c]) == 0)
                {
                    numeric = false;
                    break;
                }
            }
            if(numeric == true && i == parts.size() - 1)
            {
                amount = atoi(parts[i].c_str());
                haveAmount = true;
            }
            else
            {
                itemName += " ";
                itemName += parts[i];
            }
        }
        if(haveAmount == false)
            amount = 1;

        int id = world->GetItemIdByName(itemName);
        if(id < 0)
        {
            AddLine(std::string("No item called '") + itemName + "'", 1.0f, 0.3f, 0.3f);
            return false;
        }

        int given = world->GiveItemToPlayer(id, amount);
        char buf[128];
        if(given <= 0)
        {
            sprintf(buf, "No room for %s", world->itemTypes[id - 250].name.c_str());
            AddLine(buf, 1.0f, 0.3f, 0.3f);
        }
        else if(given < amount)
        {
            sprintf(buf, "Given %d x %s (pack full)", given, world->itemTypes[id - 250].name.c_str());
            AddLine(buf, 1.0f, 1.0f, 0.4f);
        }
        else
        {
            sprintf(buf, "Given %d x %s", given, world->itemTypes[id - 250].name.c_str());
            AddLine(buf, 1.0f, 1.0f, 0.4f);
        }
        return true;
    }

    if(cmd == "seed")
    {
        char buf[64];
        sprintf(buf, "Seed: %u", world->worldSeed);
        AddLine(buf, 1.0f, 1.0f, 0.4f);
        return true;
    }

#if MC_DEBUG_MODE
    if(cmd == "tp" || cmd == "teleport")
    {
        if(parts.size() < 2)
        {
            AddLine("Usage: /tp village | /tp spawn | /tp <x> <z> | /tp <x> <y> <z>", 1.0f, 0.3f, 0.3f);
            return false;
        }
        std::string dest = Lower(parts[1]);
        if(dest == "village" || dest == "well")
        {
            if(!world->lastVillageValid)
            {
                AddLine("No village yet. Debug stick in air: Force village here.", 1.0f, 0.3f, 0.3f);
                return false;
            }
            world->debugTpDest = Vector3((float)world->lastVillageX + 0.5f,
                                         (float)world->lastVillageY + world->playerGrowth - 0.05f,
                                         (float)world->lastVillageZ + 0.5f);
            world->debugTpPending = true;
            char buf[80];
            sprintf(buf, "Teleporting to village %d, %d, %d",
                    world->lastVillageX, world->lastVillageY, world->lastVillageZ);
            AddLine(buf, 1.0f, 1.0f, 0.4f);
            return true;
        }
        if(dest == "spawn")
        {
            world->debugTpDest = world->playerSpawnPointPosition;
            world->debugTpPending = true;
            AddLine("Teleporting to spawn", 1.0f, 1.0f, 0.4f);
            return true;
        }

        float x = 0.0f, y = -1.0f, z = 0.0f;
        if(parts.size() == 3)
        {
            if(sscanf(parts[1].c_str(), "%f", &x) != 1 || sscanf(parts[2].c_str(), "%f", &z) != 1)
            {
                AddLine("Usage: /tp <x> <z> or /tp <x> <y> <z>", 1.0f, 0.3f, 0.3f);
                return false;
            }
        }
        else if(parts.size() >= 4)
        {
            if(sscanf(parts[1].c_str(), "%f", &x) != 1 ||
               sscanf(parts[2].c_str(), "%f", &y) != 1 ||
               sscanf(parts[3].c_str(), "%f", &z) != 1)
            {
                AddLine("Usage: /tp <x> <y> <z>", 1.0f, 0.3f, 0.3f);
                return false;
            }
        }
        else
        {
            AddLine("Usage: /tp village | /tp spawn | /tp <x> <z> | /tp <x> <y> <z>", 1.0f, 0.3f, 0.3f);
            return false;
        }

        world->debugTpDest = Vector3(x, y, z);
        world->debugTpPending = true;
        char buf[80];
        if(y < 0.0f)
            sprintf(buf, "Teleporting to %.0f, ground, %.0f", x, z);
        else
            sprintf(buf, "Teleporting to %.0f, %.0f, %.0f", x, y, z);
        AddLine(buf, 1.0f, 1.0f, 0.4f);
        return true;
    }
#endif

    if(cmd == "time")
    {
        if(parts.size() < 2)
        {
            AddLine("Usage: /time set <value> | /time add <hours> | /time query", 1.0f, 0.3f, 0.3f);
            return false;
        }
        std::string sub = Lower(parts[1]);
        if(sub == "query" || sub == "querydaytime")
        {
            char buf[64];
            sprintf(buf, "Time is %.0f:00", world->worldDayTime);
            AddLine(buf, 1.0f, 1.0f, 0.4f);
            return true;
        }
        if(sub == "set")
        {
            if(parts.size() < 3)
            {
                AddLine("Usage: /time set <day|noon|night|midnight|sunrise|0-23>", 1.0f, 0.3f, 0.3f);
                return false;
            }
            std::string val = Lower(parts[2]);
            float hours = -1.0f;
            if(val == "day" || val == "sunrise")
                hours = 8.0f;
            else if(val == "noon")
                hours = 12.0f;
            else if(val == "sunset")
                hours = 18.0f;
            else if(val == "night")
                hours = 20.0f;
            else if(val == "midnight")
                hours = 0.0f;
            else
            {
                int n = 0;
                if(sscanf(parts[2].c_str(), "%d", &n) == 1)
                {
                    if(n >= 1000)
                    {
                        hours = fmodf((n % 24000) / 24000.0f * 24.0f + 6.0f, 24.0f);
                    }
                    else
                        hours = (float)n;
                }
            }
            if(hours < 0.0f)
            {
                AddLine("Unknown time. Try day, noon, night, or 0-23.", 1.0f, 0.3f, 0.3f);
                return false;
            }
            SetTimeHours(world, hours);
            char buf[64];
            sprintf(buf, "Set the time to %.0f:00", world->worldDayTime);
            AddLine(buf, 1.0f, 1.0f, 0.4f);
            return true;
        }
        if(sub == "add")
        {
            if(parts.size() < 3)
            {
                AddLine("Usage: /time add <hours>", 1.0f, 0.3f, 0.3f);
                return false;
            }
            int n = 0;
            if(sscanf(parts[2].c_str(), "%d", &n) != 1)
            {
                AddLine("Usage: /time add <hours>", 1.0f, 0.3f, 0.3f);
                return false;
            }
            SetTimeHours(world, world->worldDayTime + (float)n);
            char buf[64];
            sprintf(buf, "Set the time to %.0f:00", world->worldDayTime);
            AddLine(buf, 1.0f, 1.0f, 0.4f);
            return true;
        }
        AddLine("Usage: /time set <value> | /time add <hours> | /time query", 1.0f, 0.3f, 0.3f);
        return false;
    }

    if(cmd == "weather" || cmd == "toggledownfall")
    {
        if(cmd == "toggledownfall")
        {
            int next = (world->worldWeather->GetWeatherType() == 1) ? 0 : 1;
            SetWeather(world, next, 600.0f);
            AddLine(next ? "Rain started." : "Rain stopped.", 1.0f, 1.0f, 0.4f);
            return true;
        }
        if(parts.size() < 2)
        {
            AddLine(world->worldWeather->GetWeatherType() == 1 ? "Weather: rain" : "Weather: clear", 1.0f, 1.0f, 0.4f);
            return true;
        }
        std::string kind = Lower(parts[1]);
        float duration = 600.0f;
        if(parts.size() >= 3)
        {
            int sec = 0;
            if(sscanf(parts[2].c_str(), "%d", &sec) == 1 && sec > 0)
                duration = (float)sec;
        }
        if(kind == "clear" || kind == "sun")
        {
            SetWeather(world, 0, duration);
            AddLine("Changing to clear weather", 1.0f, 1.0f, 0.4f);
            return true;
        }
        if(kind == "rain" || kind == "rainy")
        {
            SetWeather(world, 1, duration);
            AddLine("Changing to rain", 1.0f, 1.0f, 0.4f);
            return true;
        }
        if(kind == "thunder" || kind == "thunderstorm" || kind == "storm")
        {
            SetWeather(world, 1, duration);
            AddLine("No thunderstorms yet. Changing to rain.", 1.0f, 1.0f, 0.4f);
            return true;
        }
        AddLine("Usage: /weather <clear|rain|thunder> [seconds]", 1.0f, 0.3f, 0.3f);
        return false;
    }

    AddLine("Unknown command. Type /help", 1.0f, 0.3f, 0.3f);
    return false;
}
