// The settings backup: a marker, then each saved file as [number][length][bytes], in order.
// Reads it in pieces, as it arrives. No Arduino calls, so it is unit-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

static const char BACKUP_MARK[] = "C3BK1\n";
static const size_t BACKUP_MARK_LEN = sizeof(BACKUP_MARK) - 1;
static const size_t BACKUP_HEADER_LEN = 5;               // file number, then length, low byte first
static const uint32_t BACKUP_FILE_MAX = 65536;

inline void backupHeader(uint8_t* out, int file, uint32_t length) {
  out[0] = (uint8_t)file;
  for (int i = 0; i < 4; i++) out[1 + i] = (uint8_t)(length >> (8 * i));
}

// Sink: bool begin(int file), bool write(const uint8_t*, size_t), bool end().
// The file number is checked against the expected order, so an upload cannot name a path.
template <int FILES>
class BackupReader {
public:
  template <typename Sink> bool feed(const uint8_t* p, size_t n, Sink& sink) {
    while (n && !failed) {
      if (marked < BACKUP_MARK_LEN) {
        failed = *p++ != (uint8_t)BACKUP_MARK[marked++]; n--;
      } else if (!left) {                                  // between files: collect the next header
        if (next >= FILES) { failed = true; break; }
        header[have++] = *p++; n--;
        if (have == BACKUP_HEADER_LEN) {
          have = 0;
          for (int i = 0; i < 4; i++) left |= (uint32_t)header[1 + i] << (8 * i);
          failed = header[0] != next || left > BACKUP_FILE_MAX || !sink.begin(next);
          if (!failed && !left) finish(sink);
        }
      } else {
        const size_t take = n < left ? n : left;
        failed = !sink.write(p, take);
        p += take; n -= take; left -= take;
        if (!failed && !left) finish(sink);
      }
    }
    return !failed;
  }
  bool complete() const { return !failed && next == FILES && !have && !left; }

private:
  template <typename Sink> void finish(Sink& sink) { failed = !sink.end(); next++; }
  uint8_t header[BACKUP_HEADER_LEN] = {};
  size_t marked = 0, have = 0;
  uint32_t left = 0;
  int next = 0;
  bool failed = false;
};
