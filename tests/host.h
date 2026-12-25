#pragma once
// Lets the firmware's interrupt on/off instructions assemble on a PC.
#include <cassert>
asm(".macro cpsid x\n.endm\n.macro cpsie x\n.endm");
