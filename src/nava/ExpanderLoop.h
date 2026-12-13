#ifndef ExpanderLoop_h
#define ExpanderLoop_h

#include "types.h"

// One iteration of the expander event loop (was MidiFx::ExpanderStep).
// main.cpp's loop() pumps expanderLoop.Step(); the stage owners are the
// existing global instances (midiFx, triggerGate, inputs, ...).
class ExpanderLoop {
public:
  void Step();
};

extern ExpanderLoop expanderLoop;

#endif
