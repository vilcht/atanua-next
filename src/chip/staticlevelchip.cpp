/*
Atanua Real-Time Logic Simulator
Copyright (c) 2008-2014 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.
Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
claim that you wrote the original software. If you use this software
in a product, an acknowledgment in the product documentation would be
appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not be
misrepresented as being the original software.

3. This notice may not be removed or altered from any source
distribution.
*/
#include "atanua.h"
#include "vecdraw.h"
#include "staticlevelchip.h"

StaticLevelChip::StaticLevelChip(int aLevel)
{
    mLevel = aLevel;
    set(0,0,2,2,NULL);
    mPin.push_back(&mOutputPin);
    if (aLevel)
    {
        mOutputPin.set(0.75, 1.5, this, "Output");
    }
    else
    {
        mOutputPin.set(0.75, 0, this, "Output");
    }
}

void StaticLevelChip::render(int aChipId)
{
    static VecShape *vcc = 0, *gnd = 0;
    if (!vcc)
    {
        vcc = new VecShape;
        vcc->moveTo(1.0f, 0.15f);
        vcc->lineTo(1.85f, 1.0f);
        vcc->lineTo(0.15f, 1.0f);
        vcc->close();
        vcc->line(1.0f, 1.0f, 1.0f, 1.75f);

        gnd = new VecShape;
        gnd->line(1.0f, 0.25f, 1.0f, 1.0f);
        gnd->setStroke(0.11f);
        gnd->line(0.2f, 1.0f, 1.8f, 1.0f);
        gnd->line(0.5f, 1.25f, 1.5f, 1.25f);
        gnd->line(0.8f, 1.5f, 1.2f, 1.5f);
    }
    (mLevel ? vcc : gnd)->draw(mX, mY, vec_symbol_color());
}

void StaticLevelChip::update(float aTick) 
{
    if (mLevel)
        mOutputPin.setState(PINSTATE_WRITE_HIGH);
    else
        mOutputPin.setState(PINSTATE_WRITE_LOW);
}    
