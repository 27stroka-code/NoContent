#pragma once
#include "MaterialTypes.h"
#include <vector>

namespace nc::materials {
// Values and immutable snapshots, never pointers into erasable map entries.
class Registry {
public:
    Registry();
    const char* put(Definition definition,const std::string& owner,bool replace=false);
    const char* remove(const std::string& id,const std::string& owner);
    void removeOwner(const std::string& owner);
    std::optional<Definition> get(const std::string& id)const;
    // Borrowed for immediate reads. Registry mutations can invalidate it.
    const Physical* physical(const std::string& id) const;
    Definition resolve(const Instance& instance)const;
    bool exists(const std::string& id)const{return definitions_.count(id)!=0;}
    std::vector<Definition> list()const;
    std::uint64_t revision()const{return revision_;}
private:
    std::map<std::string,Definition> definitions_;
    std::uint64_t revision_=0;
};
}
