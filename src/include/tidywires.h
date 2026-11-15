/*
Atanua Real-Time Logic Simulator - wire tidying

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
#ifndef TIDYWIRES_H
#define TIDYWIRES_H

// Deterministically tidy up the wiring of the foreground design (or only the
// multi-selected wires, if any are selected). Never changes connectivity.
// The caller records the undo step. Returns the number of changes made.
int do_tidy_wires();

#endif
