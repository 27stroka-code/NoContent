#include "TextBuffer.h"
#include <algorithm>
#include <cmath>

namespace nc {
bool validTextUtf8(const std::string& s,bool multi){
    for(std::size_t i=0;i<s.size();){auto c=static_cast<unsigned char>(s[i]);
        if(c<32){if(!multi||(c!='\n'&&c!='\r'&&c!='\t'))return false;++i;continue;}if(c==127)return false;
        if(c<128){++i;continue;}std::size_t n=c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
        if(!n||i+n>s.size())return false;for(std::size_t j=1;j<n;++j)if((static_cast<unsigned char>(s[i+j])&0xc0)!=0x80)return false;
        auto b=static_cast<unsigned char>(s[i+1]);if((c==0xe0&&b<0xa0)||(c==0xed&&b>=0xa0)||(c==0xf0&&b<0x90)||(c==0xf4&&b>0x8f))return false;i+=n;
    }return true;
}
namespace {
std::size_t previous(const std::string& s,std::size_t p){if(!p)return 0;--p;while(p&&(static_cast<unsigned char>(s[p])&0xc0)==0x80)--p;return p;}
std::size_t next(const std::string& s,std::size_t p){if(p>=s.size())return s.size();++p;while(p<s.size()&&(static_cast<unsigned char>(s[p])&0xc0)==0x80)++p;return p;}
std::size_t start(const std::string& s,std::size_t p){if(!p)return 0;auto n=s.rfind('\n',p-1);return n==std::string::npos?0:n+1;}
std::size_t end(const std::string& s,std::size_t p){auto n=s.find('\n',p);return n==std::string::npos?s.size():n;}
std::size_t column(const std::string& s,std::size_t a,std::size_t b){std::size_t c=0;for(;a<b;a=next(s,a))c+=s[a]=='\t'?4-c%4:s[a]=='\r'?0:1;return c;}
std::size_t atColumn(const std::string& s,std::size_t p,std::size_t c){std::size_t n=0;while(p<s.size()&&s[p]!='\n'){auto d=s[p]=='\t'?4-n%4:s[p]=='\r'?0:1;if(n+d>c)break;n+=d;p=next(s,p);}return p;}
void remember(std::vector<std::string>& history,const std::string& s){if(history.size()==8)history.erase(history.begin());history.push_back(s);}
}
void TextBuffer::reset(const std::string&){caret=anchor=firstLine=firstColumn=0;undo.clear();redo.clear();}
std::pair<std::size_t,std::size_t> TextBuffer::location(const std::string& s)const{return {std::count(s.begin(),s.begin()+std::min(caret,s.size()),'\n'),column(s,start(s,caret),caret)};}
std::string TextBuffer::selection(const std::string& s)const{return s.substr(std::min(caret,anchor),std::max(caret,anchor)-std::min(caret,anchor));}
std::vector<std::array<double,4>> TextBuffer::selectionBoxes(const std::string& s,double w,double h)const{
    std::vector<std::array<double,4>> result;if(caret==anchor)return result;auto a=std::min(caret,anchor),b=std::max(caret,anchor);std::size_t p=0,row=0;
    while(p<=s.size()){
        auto e=end(s,p);if(row>=firstLine&&double(row-firstLine)*lineHeight<h-10&&b>p&&a<=e){
            double x1=double(column(s,p,std::max(p,a)))-double(firstColumn),x2=double(column(s,p,std::min(e,b)))-double(firstColumn);
            if(b>e)x2+=1;double left=std::max(8.,8+x1*cellWidth),right=std::min(w-8,8+x2*cellWidth);if(right>left)result.push_back({left,5+double(row-firstLine)*lineHeight,right-left,lineHeight});
        }
        if(e==s.size()||(row>firstLine&&double(row-firstLine)*lineHeight>=h))break;p=e+1;++row;
    }return result;
}
bool TextBuffer::insert(std::string& s,const std::string& value,bool history){
    auto a=std::min(caret,anchor),b=std::max(caret,anchor);if(s.size()-(b-a)+value.size()>limit||!validTextUtf8(value))return false;
    if(a==b&&value.empty())return false;if(history){remember(undo,s);redo.clear();}s.replace(a,b-a,value);caret=anchor=a+value.size();return true;
}
bool TextBuffer::key(std::string& s,int key,int mods){
    bool shift=mods&1,ctrl=mods&2;auto move=[&](std::size_t p){caret=p;if(!shift)anchor=caret;};
    if(ctrl&&key==65){anchor=0;caret=s.size();return false;}
    if(ctrl&&(key==90||key==89)){
        auto& from=(key==89||shift)?redo:undo;auto& to=(key==89||shift)?undo:redo;if(from.empty())return false;remember(to,s);s=std::move(from.back());from.pop_back();caret=anchor=std::min(caret,s.size());while(caret&&caret<s.size()&&(static_cast<unsigned char>(s[caret])&0xc0)==0x80)--caret;anchor=caret;return true;
    }
    if(key==263){move(!shift&&caret!=anchor?std::min(caret,anchor):previous(s,caret));return false;}
    if(key==262){move(!shift&&caret!=anchor?std::max(caret,anchor):next(s,caret));return false;}
    if(key==268){move(ctrl?0:start(s,caret));return false;}if(key==269){move(ctrl?s.size():end(s,caret));return false;}
    if(key==265||key==264||key==266||key==267){auto p=start(s,caret),c=column(s,p,caret);int count=key==266||key==267?12:1;for(int i=0;i<count;++i){if(key==265||key==266){if(!p)break;p=start(s,p-1);}else{auto e=end(s,p);if(e==s.size())break;p=e+1;}}move(atColumn(s,p,c));return false;}
    if(key==259||key==261){if(caret==anchor){if(key==259)anchor=previous(s,caret);else anchor=next(s,caret);}return insert(s,"");}
    if(key==257){auto p=start(s,caret);std::string indent;while(p<caret&&(s[p]==' '||s[p]=='\t'))indent+=s[p++];if(caret&&s[caret-1]=='{')indent+="    ";return insert(s,"\n"+indent);}
    if(key==258)return insert(s,std::string(4-location(s).second%4,' '));return false;
}
void TextBuffer::click(const std::string& s,double x,double y,bool extend){
    auto row=firstLine+std::size_t(std::max(0.,std::floor(y/lineHeight))),col=firstColumn+std::size_t(std::max(0.,std::floor(x/cellWidth+.5)));std::size_t p=0;
    for(std::size_t r=0;r<row;++r){auto e=end(s,p);if(e==s.size()){p=e;break;}p=e+1;}caret=atColumn(s,p,col);if(!extend)anchor=caret;
}
void TextBuffer::reveal(const std::string& s,double w,double h){auto [row,col]=location(s);auto rows=std::size_t(std::max(1.,std::floor((h-10)/lineHeight))),cols=std::size_t(std::max(1.,std::floor((w-16)/cellWidth)));if(row<firstLine)firstLine=row;if(row>=firstLine+rows)firstLine=row-rows+1;if(col<firstColumn)firstColumn=col;if(col>=firstColumn+cols)firstColumn=col-cols+1;}
void TextBuffer::scroll(const std::string& s,double x,double y,double w,double h){
    const auto rows=std::size_t(std::max(1.,std::floor((h-10)/lineHeight))),total=std::size_t(std::count(s.begin(),s.end(),'\n'))+1;
    firstLine=std::size_t(std::clamp(double(firstLine)-y*3,0.,double(total>rows?total-rows:0)));std::size_t longest=0,p=0;while(p<s.size()){auto e=end(s,p);longest=std::max(longest,column(s,p,e));p=e==s.size()?e:e+1;}
    const auto cols=std::size_t(std::max(1.,std::floor((w-16)/cellWidth)));firstColumn=std::size_t(std::clamp(double(firstColumn)-x*3,0.,double(longest>cols?longest-cols:0)));
}
std::string TextBuffer::visible(const std::string& s,double w,double h)const{
    std::string out;std::size_t p=0;for(std::size_t r=0;r<firstLine;++r){auto e=end(s,p);if(e==s.size())return {};p=e+1;}
    auto rows=std::size_t(std::max(1.,std::floor((h-10)/lineHeight))),cols=std::size_t(std::max(1.,std::floor((w-16)/cellWidth)));
    for(std::size_t r=0;r<rows&&p<=s.size();++r){auto e=end(s,p);std::size_t c=0;for(auto i=p;i<e;i=next(s,i)){if(s[i]=='\r')continue;auto n=s[i]=='\t'?4-c%4:1;if(c+n>firstColumn&&c<firstColumn+cols){if(s[i]=='\t')out.append(std::min(c+n,firstColumn+cols)-std::max(c,firstColumn),' ');else out.append(s,i,next(s,i)-i);}c+=n;}if(e==s.size())break;out+='\n';p=e+1;}return out;
}
}
