#pragma once
#include <cstdint>

namespace nc::browser {
constexpr unsigned protocol = 0x4e434202;
constexpr int maxWidth=1280, maxHeight=800;
constexpr float pageScale=1.5f;
constexpr int maxViewWidth=int(maxWidth/pageScale), maxViewHeight=int(maxHeight/pageScale);
constexpr unsigned queueSize=64;
constexpr std::uint64_t jobLimit=2'300'000'000ull;
enum class Op : unsigned {
    navigate, back, forward, reload, resize, focus, hidden, move, click, scroll, key, text, close,
    imeCompose, imeCommit, imeCancel
};
struct Command {
    Op op;
    int a,b,c,d;
    char text[2048];
};
struct Shared {
    unsigned version, read, write, frame;
    int width, height, initialized, closed;
    int caretX, caretY, caretHeight;
    char title[256], url[2048], status[256];
    Command commands[queueSize];
    unsigned char bgra[maxWidth*maxHeight*4];
};
}
