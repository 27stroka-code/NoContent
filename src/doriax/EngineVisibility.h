#pragma once

namespace nc {
template<class Pointer>
void setLocalVisible(const Pointer& object, bool visible){
#ifdef NC_DORIAX_LEGACY
    object->setVisibleOnly(visible);
#else
    object->setVisible(visible);
#endif
}
}
