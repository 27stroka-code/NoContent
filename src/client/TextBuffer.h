#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <array>

namespace nc {
bool validTextUtf8(const std::string& text,bool multiline=true);
// Renderer-independent UTF-8 editor, shared by all Workspace mods.
struct TextBuffer {
    std::size_t caret=0,anchor=0,firstLine=0,firstColumn=0;
    std::vector<std::string> undo,redo;
    static constexpr std::size_t limit=128*1024;
    double cellWidth=8.4,lineHeight=19;
    void reset(const std::string& text);
    bool insert(std::string& text,const std::string& value,bool history=true);
    bool key(std::string& text,int key,int modifiers);
    void click(const std::string& text,double x,double y,bool extend=false);
    void reveal(const std::string& text,double width,double height);
    void scroll(const std::string& text,double x,double y,double width,double height);
    std::string visible(const std::string& text,double width,double height)const;
    std::pair<std::size_t,std::size_t> location(const std::string& text)const;
    std::string selection(const std::string& text)const;
    std::vector<std::array<double,4>> selectionBoxes(const std::string& text,double width,double height)const;
};
}
