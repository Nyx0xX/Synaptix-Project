#ifndef TWK_CLASS_H
#define TWK_CLASS_H

#include "core/Extension.h"

class Twk_Class : public ISynaptixExtension {
public:
    virtual const char* GetName() override { return "Class Tweaks"; }
    virtual void Install(uintptr_t baseAddr) override;
};

#endif // TWK_CLASS_H
