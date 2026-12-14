#pragma once
#include <stdint.h>
#include <string.h>
#if defined(STM32F413xx) && !defined(PAGER_BOOK_SIM)
#include <stm32f4xx_hal.h>
#else
// Native tests share a flash image across instances. Set writesLeft to cut power.
#ifndef PAGER_BOOK_SIM
#define PAGER_BOOK_SIM
#endif
#endif

namespace pager {
namespace book_storage {
constexpr uint32_t base = 0x08007000u;
constexpr unsigned words = 4096 / sizeof(uint32_t);
#ifdef PAGER_BOOK_SIM
struct Image {
  uint32_t data[words];
  int writesLeft = -1;
  Image() { memset(data, 0xff, sizeof data); }
};
inline Image &image() { static Image sim; return sim; }
inline uint32_t read(unsigned i) { return image().data[i]; }
inline bool program(unsigned i, uint32_t value) {
  if (i >= words || read(i) != UINT32_MAX || image().writesLeft == 0) return false;
  if (image().writesLeft > 0) --image().writesLeft;
  image().data[i] = value;
  return true;
}
#else
// Linker symbols for the NUCLEO-F413ZH core. Reject a build that would overlap.
extern "C" { extern uint8_t _sidata[], _sdata[], _edata[]; }
inline uint32_t read(unsigned i) {
  return *reinterpret_cast<volatile const uint32_t *>(base + i * 4);
}
inline bool program(unsigned i, uint32_t value) {
  if (i >= words || read(i) != UINT32_MAX ||
      uintptr_t(_sidata) < 0x08020000u ||
      uintptr_t(_sidata) + (uintptr_t(_edata)-uintptr_t(_sdata)) > 0x08040000u) return false;
  bool ok = HAL_FLASH_Unlock() == HAL_OK;
  if (ok) ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, base + i * 4, value) == HAL_OK;
  if (HAL_FLASH_Lock() != HAL_OK) ok = false;
  if (FLASH->ACR & FLASH_ACR_DCEN) {
    __HAL_FLASH_DATA_CACHE_DISABLE();
    __HAL_FLASH_DATA_CACHE_RESET();
    __HAL_FLASH_DATA_CACHE_ENABLE();
  }
  return ok && read(i) == value;
}
#endif
} // namespace book_storage

// Call begin() once at boot. current is one-based, zero only for an empty book.
// Commit last: each tail has bit 31 set, so even a torn tail cannot be a commit.
// A commit is [code][~code][CRC16]. A selection alone consumes a single word.
// A failed append leaves the new state in RAM and returns false until reboot.
struct OfflineBook {
  uint8_t count = 0, current = 0;
  bool pending = false;
  char tails[8][5] = {};

  void begin() {
    *this = OfflineBook();
    for (unsigned i=0; i<book_storage::words; ++i) {
      uint32_t w = book_storage::read(i);
      if (w == UINT32_MAX) continue;
      next = i+1;
      uint8_t code = w >> 24;
      if (code >= 128 || uint8_t(w >> 16) != uint8_t(~code)) continue;
      if (code >= 96) {
        uint8_t sel = code & 15;
        if (sel && sel <= count && commit(code, tails, count, i) == w) {
          current = sel;
          pending = (code & 16) != 0;
        }
        continue;
      }
      uint8_t n = code / 9, sel = code % 9;
      if (!valid(n,sel) || i < n) continue;
      char buf[8][5] = {};
      uint8_t j = 0;
      for (; j<n; ++j) {
        uint32_t raw = book_storage::read(i-n+j);
        if (!(raw >> 31)) break;
        raw &= 0x7fffffffu;
        memcpy(buf[j],&raw,4);
        if (!fourDigits(buf[j])) break;
      }
      if (j != n || commit(code,buf,n,i) != w) continue;
      memcpy(tails,buf,sizeof tails);
      count=n; current=sel; pending=false;
    }
  }

  // digits points at exactly n * 4 ASCII digits inside a larger input frame.
  bool sync(uint8_t n, uint8_t sel, const char *digits) {
    if (!valid(n,sel) || (n && !digits)) return false;
    bool changed = n != count;
    for (uint8_t i=0;i<n;++i) {
      if (!fourDigits(digits+4*i)) return false;
      if (memcmp(tails[i],digits+4*i,4)) changed = true;
    }
    if (!changed && sel==current && !pending) return !failed;
    if (changed) {
      memset(tails,0,sizeof tails);
      for (uint8_t i=0;i<n;++i) memcpy(tails[i],digits+4*i,4);
    }
    count=n; current=sel; pending=false;
    return save(changed);
  }

  bool cycle() {
    if (!count) return false;
    if (count==1) return !failed;
    current = current==count ? 1 : current+1;
    pending = true;
    return save(false);
  }

 private:
  unsigned next = 0;
  bool failed = false;
  static bool valid(uint8_t n, uint8_t sel) {
    return n <= 8 && sel <= n && (!n || sel);
  }
  static bool fourDigits(const char *s) {
    for (int k=0;k<4;++k) if (s[k]<'0' || s[k]>'9') return false;
    return true;
  }
  static uint32_t commit(uint8_t code, const char (*rows)[5], uint8_t n, unsigned at) {
    uint16_t crc = 0xffffu ^ (uint16_t(code)<<8) ^ at;
    for (uint8_t i=0;i<n;++i) for (int k=0;k<4;++k) {
      crc ^= uint16_t(rows[i][k]) << 8;
      for (int b=0;b<8;++b) crc = uint16_t((crc<<1)^((crc&0x8000)?0x1021:0));
    }
    return (uint32_t(code)<<24) | (uint32_t(uint8_t(~code))<<16) | crc;
  }
  bool save(bool full) {
    if (failed) return false;
    failed = true;
    if (next + (full ? count : 0) >= book_storage::words) return false;
    if (full) for (uint8_t i=0;i<count;++i) {
      uint32_t raw;
      memcpy(&raw,tails[i],4);
      if (!book_storage::program(next,raw|0x80000000u)) return false;
      ++next;
    }
    uint8_t code = full ? count*9+current : (pending?112:96)+current;
    if (!book_storage::program(next,commit(code,tails,count,next))) return false;
    ++next;
    failed = false;
    return true;
  }
};
} // namespace pager
