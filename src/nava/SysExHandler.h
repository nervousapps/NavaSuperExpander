#ifndef SysExHandler_h
#define SysExHandler_h

#include "types.h"

/* Wire format:  F0 7D 4E <cmd> [payload...] F7
 *
 * 7D is the MIDI "non-commercial / educational" manufacturer ID, reserved for
 * exactly this kind of private work, so it cannot collide with a real
 * manufacturer's SysEx. 4E ('N') identifies NAVA inside it.
 *
 * Every message has the same shape: the command byte, then whatever payload
 * that command defines, then the end-of-exclusive byte. There are no address
 * words - this build has exactly one setup page - so a capture of a dump can
 * be replayed as a restore byte for byte. The command used to carry two
 * always-zero address words while the identity and end messages did not, and
 * the host tool never sent them: a dump could not be parsed back and a
 * restore was silently dropped. One shape for every message is the fix.
 *
 *   03                     identity request ("what are you?")
 *   01                     dump request ("send me your setup")
 *   11 <74 enc>            one 64-byte setup page
 *   13 <version>           identity answer
 *   7F                     end of a dump
 *
 * A setup page payload is always exactly SYSEX_ENC_MAX bytes: 64 EEPROM bytes
 * carry 8 bits each while MIDI data bytes carry 7, so the page travels as ten
 * groups of one high-bit byte and seven 7-bit remainders.
 *
 * These are protocol constants, so they live in the header rather than being
 * private to the .cpp: anything that speaks the format - including the host
 * tool and the host test suite - needs the same numbers.
 */
#define SYSEX_ID 0x7D           // non-commercial / educational
#define SYSEX_DEV 0x4E          // 'N'
#define SYSEX_CMD_DUMP_REQ 0x01 // "send me your setup"
#define SYSEX_CMD_ID_REQ 0x03   // "what are you?"
#define SYSEX_CMD_SETUP 0x11    // the 64-byte EEPROM setup page
#define SYSEX_CMD_ID 0x13       // the answer to ID_REQ
#define SYSEX_CMD_END 0x7F      // end-of-dump marker
#define SYSEX_ENC_MAX 74        // 64 raw bytes -> 74 encoded

class SysExHandler {
public:
  void HandleSystemExclusive(byte *array, byte size);
  static void HandleSystemExclusive_cb(byte *array, byte size);
  byte SysExDecode(const byte *src, byte n, byte *dst, byte maxOut);
  byte SysExEncode(const byte *src, byte n, byte *dst);
  // TRUE when the page was read from EEPROM. A dump that could not be read is
  // reported as such rather than sent as if it were a real setup. A successful
  // dump ends with the end-of-dump marker, so a capture is complete on its own.
  boolean SysExDumpSetup();
  void SysExSendEnd();
  void SysExSendIdentity();
  void SysExSendPage(byte cmd, const byte *data);
};

extern SysExHandler sysex;

#endif
