#pragma once
#include <stdint.h>
#include <string.h>

// One point of the dashboard graphs: what happened during one interval.
struct Sample {
  uint16_t blocked, allowed;   // lookups during the interval
};

// The newest N samples, read oldest first.
template <int N>
class History {
public:
  void add(uint32_t blocked, uint32_t allowed) {
    data[next] = Sample{clamp(blocked), clamp(allowed)};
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

// Lookups per interval for one device, oldest first; the last one is still filling.
template <int N>
struct Buckets {
  uint16_t n[N];
  void count() { if (n[N - 1] < 65535) n[N - 1]++; }
  void add(const Buckets& other) {
    for (int i = 0; i < N; i++) n[i] = n[i] + other.n[i] > 65535 ? 65535 : n[i] + other.n[i];
  }
  void shift() { memmove(n, n + 1, sizeof(n) - sizeof(n[0])); n[N - 1] = 0; }
};
