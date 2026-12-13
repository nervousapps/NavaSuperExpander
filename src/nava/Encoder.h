#ifndef Encoder_h
#define Encoder_h

#include "types.h"

class Encoder {
public:
  // Dispatch one encoder step to the configuration page that owns it.
  void EncGet();
  // Read the encoder pins and turn an edge into m_encStep.
  void EncScan();
  // Turn encoder ticks into a numeric value, with the two-tick debounce.
  int EncAdjust(int value, int dif);

  byte m_encoder_A = 0;
  byte m_encoder_B = 0;
  byte m_encoder_A_prev = 0;
  signed char m_encStep = 0;
  int m_encAccum = 0;
  boolean m_encSwValue[2] = {FALSE, FALSE};
  boolean m_encSwState = FALSE;

private:
  // One method per configuration page. EncGet() only dispatches to them, so
  // a page can be read - and changed - without walking through the others.
  void EncHatPage();
  void EncSyncPage();
  void EncBehavPage();
  void EncProbPage();
  void EncHumiPage();
  void EncEchoPage();
  void EncDivPage();
  void EncVelRampPage();
  void EncFlamPage();
};

extern Encoder encoder;

#endif
