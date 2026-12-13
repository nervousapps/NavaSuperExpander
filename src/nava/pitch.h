#ifndef pitch_h
#define pitch_h

// Pitch <-> instrument routing tables — was a section of types.h; types.h includes this file
// at the cut point, after the base types it needs.

// Drum-machine MIDI note routing - one copy shared by the note handlers,
// the FX engine and roll, instead of four identical switch statements.
// 255 / 0 mean "no instrument" for their direction.
static inline byte InstForNote(byte pitch) {
  switch (pitch) {
  case 35:
  case 36:
    return BD;
  case 38:
  case 40:
    return SD;
  case 41:
    return LT;
  case 45:
  case 47:
  case 48:
    return MT;
  case 50:
    return HT;
  case 34:
    return RM;
  case 39:
    return HC;
  case 42:
    return CH;
  case 46:
    return OH;
  case 51:
    return RIDE;
  case 49:
    return CRASH;
  // Note 60 is TRIG-1's own note (upstream v1.0.1 used it for the same pin).
  // It is a voice, so every shared instrument path - the FX chain, mute, gate,
  // the trigger gate - treats it exactly like a drum. The one difference is
  // which effects may reach it, and that lives in FxActiveForInst.
  case TRIG1_NOTE:
    return TRIG_OUT;
  default:
    return 255;
  }
}

static inline byte NoteForInst(byte inst) {
  switch (inst) {
  case BD:
    return 36;
  case SD:
    return 38;
  case LT:
    return 41;
  case MT:
    return 47;
  case HT:
    return 50;
  case RM:
    return 34;
  case HC:
    return 39;
  case CH:
    return 42;
  case OH:
    return 46;
  case CRASH:
    return 49;
  case RIDE:
    return 51;
  default:
    return 0;
  }
}


#endif // pitch_h
