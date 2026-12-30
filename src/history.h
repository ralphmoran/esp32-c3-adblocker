#pragma once
#include <stdint.h>

// One point of the dashboard graphs: what happened during one interval.
struct Sample {
  int16_t temp10;              // chip temperature in tenths of a degree C
  uint16_t blocked, allowed;   // lookups during the interval
};

// The newest N samples, read oldest first.
template <int N>
class History {
public:
  void add(float temperature, uint32_t blocked, uint32_t allowed) {
    data[next] = Sample{(int16_t)(temperature * 10), clamp(blocked), clamp(allowed)};
    next = (next + 1) % N;
    if (count < N) count++;
  }
  int size() const { return count; }
  const Sample& at(int i) const { return data[(next - count + i + N) % N]; }

private:
  static uint16_t clamp(uint32_t n) { return n > 65535 ? 65535 : (uint16_t)n; }
  Sample data[N] = {};
  int next = 0, count = 0;
};
