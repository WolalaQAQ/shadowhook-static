// Copyright (c) 2021-2026 ByteDance Inc. and shadowhook-static contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SH_TRAMPO_MAPS_MAX_CANDIDATES 32
#define SH_TRAMPO_MAPS_MIN_ADDR       ((uintptr_t)0x10000)

typedef struct {
  uintptr_t addrs[SH_TRAMPO_MAPS_MAX_CANDIDATES];
  uintptr_t dists[SH_TRAMPO_MAPS_MAX_CANDIDATES];
  size_t count;
} sh_trampo_maps_candidates_t;

typedef struct {
  uintptr_t min_page;
  uintptr_t max_end;
  uintptr_t mid;
  size_t page_size;
  uintptr_t prev_end;
  bool valid;
  bool done;
  bool saw_any_mapping;
  uint8_t state;  // 0: start hex, 1: end hex, 2: skip to newline
  uintptr_t cur_start;
  uintptr_t cur_end;
  bool start_digits;
  bool end_digits;
  bool overflow;
  sh_trampo_maps_candidates_t candidates;
} sh_trampo_maps_scanner_t;

static inline bool sh_trampo_maps_page_bounds(uintptr_t range_low, uintptr_t range_high, size_t page_size,
                                              uintptr_t *out_min_page, uintptr_t *out_max_end) {
  if (page_size < 4096 || (page_size & (page_size - 1)) != 0) return false;
  uintptr_t floor_addr = range_low < SH_TRAMPO_MAPS_MIN_ADDR ? SH_TRAMPO_MAPS_MIN_ADDR : range_low;
  if (floor_addr > range_high) return false;

  uintptr_t mask = (uintptr_t)(page_size - 1);
  if (floor_addr > UINTPTR_MAX - mask) return false;
  uintptr_t min_page = (floor_addr + mask) & ~mask;

  uintptr_t max_end = (range_high == UINTPTR_MAX) ? (UINTPTR_MAX & ~mask) : ((range_high + 1) & ~mask);
  if (max_end <= min_page || (max_end - min_page) < page_size) return false;

  *out_min_page = min_page;
  *out_max_end = max_end;
  return true;
}

static inline void sh_trampo_maps_add_candidate(sh_trampo_maps_scanner_t *s, uintptr_t addr) {
  for (size_t i = 0; i < s->candidates.count; i++) {
    if (s->candidates.addrs[i] == addr) return;
  }
  uintptr_t dist = addr >= s->mid ? (addr - s->mid) : (s->mid - addr);
  size_t pos = s->candidates.count;
  while (pos > 0) {
    uintptr_t prev_dist = s->candidates.dists[pos - 1];
    uintptr_t prev_addr = s->candidates.addrs[pos - 1];
    if (dist > prev_dist || (dist == prev_dist && addr > prev_addr)) break;
    pos--;
  }
  if (pos >= SH_TRAMPO_MAPS_MAX_CANDIDATES) return;

  size_t new_count = s->candidates.count < SH_TRAMPO_MAPS_MAX_CANDIDATES ? s->candidates.count + 1
                                                                         : SH_TRAMPO_MAPS_MAX_CANDIDATES;
  for (size_t i = new_count - 1; i > pos; i--) {
    s->candidates.addrs[i] = s->candidates.addrs[i - 1];
    s->candidates.dists[i] = s->candidates.dists[i - 1];
  }
  s->candidates.addrs[pos] = addr;
  s->candidates.dists[pos] = dist;
  s->candidates.count = new_count;
}

static inline void sh_trampo_maps_record_gap(sh_trampo_maps_scanner_t *s, uintptr_t raw_lo,
                                             uintptr_t raw_hi) {
  uintptr_t mask = (uintptr_t)(s->page_size - 1);
  if (raw_lo > UINTPTR_MAX - mask) return;
  uintptr_t gap_lo = (raw_lo + mask) & ~mask;
  uintptr_t gap_hi = raw_hi & ~mask;
  if (gap_hi <= gap_lo || (gap_hi - gap_lo) < s->page_size) return;

  uintptr_t last_start = gap_hi - s->page_size;
  uintptr_t cand;
  if (s->mid <= gap_lo) {
    cand = gap_lo;
  } else if (s->mid >= last_start) {
    cand = last_start;
  } else {
    cand = s->mid;
  }
  sh_trampo_maps_add_candidate(s, cand);

  // Keep one adjacent fallback page in multi-page gaps in case another thread
  // maps the primary candidate concurrently before mmap() runs.
  if ((gap_hi - gap_lo) >= 2 * s->page_size) {
    uintptr_t backup = (cand + s->page_size <= last_start) ? (cand + s->page_size) : (cand - s->page_size);
    sh_trampo_maps_add_candidate(s, backup);
  }
}

static inline void sh_trampo_maps_process_mapping(sh_trampo_maps_scanner_t *s, uintptr_t map_start,
                                                  uintptr_t map_end) {
  if (map_end <= map_start) return;
  s->saw_any_mapping = true;
  if (s->done) return;
  if (map_end <= s->min_page) return;

  if (map_start > s->prev_end) {
    uintptr_t gap_end = map_start < s->max_end ? map_start : s->max_end;
    sh_trampo_maps_record_gap(s, s->prev_end, gap_end);
  }
  if (map_end > s->prev_end) {
    s->prev_end = map_end;
    if (s->prev_end >= s->max_end) s->done = true;
  }
}

static inline int sh_trampo_maps_hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static inline void sh_trampo_maps_reset_line(sh_trampo_maps_scanner_t *s) {
  s->state = 0;
  s->cur_start = 0;
  s->cur_end = 0;
  s->start_digits = false;
  s->end_digits = false;
  s->overflow = false;
}

static inline bool sh_trampo_maps_scanner_init(sh_trampo_maps_scanner_t *s, uintptr_t range_low,
                                               uintptr_t range_high, size_t page_size) {
  s->min_page = 0;
  s->max_end = 0;
  s->mid = 0;
  s->page_size = page_size;
  s->prev_end = 0;
  s->valid = false;
  s->done = true;
  s->saw_any_mapping = false;
  s->candidates.count = 0;
  sh_trampo_maps_reset_line(s);

  if (!sh_trampo_maps_page_bounds(range_low, range_high, page_size, &s->min_page, &s->max_end)) {
    return false;
  }
  uintptr_t mask = (uintptr_t)(page_size - 1);
  uintptr_t span = (s->max_end - page_size) - s->min_page;
  s->mid = s->min_page + ((span / 2) & ~mask);
  s->prev_end = s->min_page;
  s->valid = true;
  s->done = false;
  return true;
}

// Returns true while more input may still discover free gaps inside [min_page, max_end).
static inline bool sh_trampo_maps_scanner_feed(sh_trampo_maps_scanner_t *s, const char *data, size_t len) {
  if (!s->valid || s->done) return false;
  for (size_t i = 0; i < len && !s->done; i++) {
    char c = data[i];
    if (s->state == 0) {
      int v = sh_trampo_maps_hex_val(c);
      if (v >= 0) {
        if (s->cur_start > (UINTPTR_MAX >> 4)) {
          s->overflow = true;
        } else {
          s->cur_start = (s->cur_start << 4) | (uintptr_t)v;
          s->start_digits = true;
        }
      } else if (c == '-' && s->start_digits && !s->overflow) {
        s->state = 1;
      } else if (c == '\n') {
        sh_trampo_maps_reset_line(s);
      } else {
        s->state = 2;
      }
    } else if (s->state == 1) {
      int v = sh_trampo_maps_hex_val(c);
      if (v >= 0) {
        if (s->cur_end > (UINTPTR_MAX >> 4)) {
          s->overflow = true;
        } else {
          s->cur_end = (s->cur_end << 4) | (uintptr_t)v;
          s->end_digits = true;
        }
      } else if ((c == ' ' || c == '\t') && s->end_digits && !s->overflow) {
        sh_trampo_maps_process_mapping(s, s->cur_start, s->cur_end);
        s->state = 2;
      } else if (c == '\n') {
        if (s->end_digits && !s->overflow) {
          sh_trampo_maps_process_mapping(s, s->cur_start, s->cur_end);
        }
        sh_trampo_maps_reset_line(s);
      } else {
        s->state = 2;
      }
    } else {
      if (c == '\n') sh_trampo_maps_reset_line(s);
    }
  }
  return !s->done;
}

static inline void sh_trampo_maps_scanner_finish(sh_trampo_maps_scanner_t *s) {
  if (!s->valid) return;
  if (!s->done && s->state == 1 && s->end_digits && !s->overflow) {
    sh_trampo_maps_process_mapping(s, s->cur_start, s->cur_end);
  }
  if (!s->done && s->saw_any_mapping && s->prev_end < s->max_end) {
    sh_trampo_maps_record_gap(s, s->prev_end, s->max_end);
  }
  s->done = true;
}

#ifdef __cplusplus
}
#endif
