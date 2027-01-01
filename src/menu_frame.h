#pragma once
#include <array>

// Copy this small description with the Present command. There is no game
// memory or renderer reference in a frame, even across a backend switch.
namespace xb03d::menuArt {
enum class Kind { None, Check, Cross, Browse, Character };
struct Mark {
    Kind kind{};
    int x=0,y=0,right=0,bottom=0;
    unsigned directions=0;
    bool dim=false;
    bool operator==(const Mark&) const=default;
};
struct Presentation {
    unsigned x=0,y=0,w=0,h=0;
    Mark row;
    std::array<Mark,4> actions{};
};
Presentation take();
void present(const Presentation&);
}
