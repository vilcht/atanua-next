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
#include "srflipflop.h"

SRFlipFlop::SRFlipFlop()
{
    set(0,0,5,5,NULL);
    mPin.push_back(&mInputPinS);
    mInputPinS.set(0, 1.25, this, "Set");
    mPin.push_back(&mClockPin);
    mClockPin.set(0, 2.25, this, "Clock");
    mPin.push_back(&mInputPinR);
    mInputPinR.set(0, 3.25, this, "Reset");

    mPin.push_back(&mOutputPinA);
    mOutputPinA.set(4.5, 1.25, this, "Output");
    mPin.push_back(&mOutputPinB);
    mOutputPinB.set(4.5, 3.25, this, "Inverted output");
    mState = 0;
    mClock = 0;

	mInputPinR.mReadOnly = 1;
	mInputPinS.mReadOnly = 1;
}



void SRFlipFlop::render(int aChipId)
{
    static VecShape *s = 0;
    if (!s)
    {
        s = new VecShape;
        s->rect(1.1f, 1.0f, 2.8f, 3.0f);
        vec_lead_right(s, 1.5f, 3.9f, 4.75f, "Q");
        vec_lead_right(s, 3.5f, 3.9f, 4.75f, "~Q~");
        vec_lead_left(s, 1.5f, 1.1f, "S");
        vec_lead_left(s, 2.5f, 1.1f, 0);
        vec_clock_mark(s, 1.1f, 2.5f);
        vec_lead_left(s, 3.5f, 1.1f, "R");
    }
    s->draw(mX, mY, vec_symbol_color());
}

void SRFlipFlop::update(float aTick) 
{
    if (mInputPinS.mNet == NULL ||
        mInputPinR.mNet == NULL ||
        mClockPin.mNet == NULL ||
        mClockPin.mNet->mState == NETSTATE_INVALID ||
        mInputPinS.mNet->mState == NETSTATE_INVALID ||
        mInputPinR.mNet->mState == NETSTATE_INVALID)
    {
        mOutputPinA.setState(gConfig.mPropagateInvalidState);
        mOutputPinB.setState(gConfig.mPropagateInvalidState);
        return;
    }


    if (mClockPin.mNet->mState == NETSTATE_HIGH)
    {
        if (mClock == 0)
        {
            mClock = 1;
            if (mInputPinS.mNet->mState != NETSTATE_LOW)
                mState = 1;
            if (mInputPinR.mNet->mState != NETSTATE_LOW)
                mState = 0;
        }
    }
    else
    {
        mClock = 0;
    }

    if (mState)
    {
        mOutputPinA.setState(PINSTATE_WRITE_HIGH);
        mOutputPinB.setState(PINSTATE_WRITE_LOW);
    }
    else
    {
        mOutputPinA.setState(PINSTATE_WRITE_LOW);
        mOutputPinB.setState(PINSTATE_WRITE_HIGH);
    }
}    
