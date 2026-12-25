#pragma once
#include <string>

// Portable ASCII keyboard. The host maps buttons, supplies elapsed seconds,
// and draws key(row,col), row, column and text using its own UI.
class CompactKeyboard
{
public:
    enum Action { None, Left, Right, Up, Down, Insert, Erase, Space, Clear, Shift, Symbols, Accept, Cancel };
    enum Result { Idle, Changed, Accepted, Cancelled };
    enum { Rows=4, Columns=10 };
    int row=1, column=0;
    bool symbols=false, upper=false, active=false;
    std::string text;

    void open(const std::string& initial, unsigned limit)
    {
        capacity=limit;
        original=text=initial.substr(0,limit);
        active=true;
        repeating=None;
    }

    char key(int y,int x) const
    {
        if(symbols) return "1234567890" "!@#$%^&*()" "[]{}+=<>?:" "/_.,;~|\x60\x22\x5c"[y*Columns+x];
        const char c="1234567890" "qwertyuiop" "asdfghjkl'" "zxcvbnm-./"[y*Columns+x];
        return upper && c>='a' && c<='z' ? c-'a'+'A' : c;
    }

    Result update(Action action, bool pressed, float seconds)
    {
        if(!active) return Idle;
        if(action==None) { repeating=None; return Idle; }
        if(!pressed)
        {
            if(action!=repeating) return Idle;
            delay-=seconds;
            if(delay>0.f) return Idle;
            delay=0.085f;
        }
        else
        {
            repeating=(action==Erase || (action>=Left && action<=Down)) ? action : None;
            delay=0.34f;
        }
        switch(action)
        {
        case Left: column=(column+Columns-1)%Columns; break;
        case Right: column=(column+1)%Columns; break;
        case Up: row=(row+Rows-1)%Rows; break;
        case Down: row=(row+1)%Rows; break;
        case Symbols: symbols=!symbols; break;
        case Shift: upper=!upper; break;
        case Accept: active=false; return Accepted;
        case Cancel: active=false; text=original; return Cancelled;
        case Clear: text.clear(); return Changed;
        case Erase:
            if(text.empty()) break;
            text.pop_back(); return Changed;
        case Space:
        case Insert:
            if(text.size()>=capacity) break;
            text+=action==Space ? ' ' : key(row,column);
            return Changed;
        default: break;
        }
        return Idle;
    }
private:
    unsigned capacity=0;
    std::string original;
    Action repeating=None;
    float delay=0;
};
