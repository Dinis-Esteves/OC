#include "tlb.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "clock.h"
#include "constants.h"
#include "log.h"
#include "memory.h"
#include "page_table.h"

typedef struct {
  bool valid;
  bool dirty;
  uint64_t last_access;
  va_t virtual_page_number;
  pa_dram_t physical_page_number;
} tlb_entry_t;

tlb_entry_t tlb_l1[TLB_L1_SIZE];
tlb_entry_t tlb_l2[TLB_L2_SIZE];

uint64_t tlb_l1_hits = 0;
uint64_t tlb_l1_misses = 0;
uint64_t tlb_l1_invalidations = 0;

uint64_t tlb_l2_hits = 0;
uint64_t tlb_l2_misses = 0;
uint64_t tlb_l2_invalidations = 0;

uint64_t get_total_tlb_l1_hits() { return tlb_l1_hits; }
uint64_t get_total_tlb_l1_misses() { return tlb_l1_misses; }
uint64_t get_total_tlb_l1_invalidations() { return tlb_l1_invalidations; }

uint64_t get_total_tlb_l2_hits() { return tlb_l2_hits; }
uint64_t get_total_tlb_l2_misses() { return tlb_l2_misses; }
uint64_t get_total_tlb_l2_invalidations() { return tlb_l2_invalidations; }

void tlb_init() {
  memset(tlb_l1, 0, sizeof(tlb_l1));
  memset(tlb_l2, 0, sizeof(tlb_l2));
  tlb_l1_hits = 0;
  tlb_l1_misses = 0;
  tlb_l1_invalidations = 0;
  tlb_l2_hits = 0;
  tlb_l2_misses = 0;
  tlb_l2_invalidations = 0;
}

tlb_entry_t* tlbl1_search(va_t virtual_page_number, op_t op) {
    for (size_t i = 0; i < TLB_L1_SIZE; i++) {
        if (tlb_l1[i].valid && tlb_l1[i].virtual_page_number == virtual_page_number) {
            if (op == OP_WRITE) {
                tlb_l1[i].dirty = true;
            }
            tlb_l1[i].last_access = get_time();
            return &tlb_l1[i];
        }
    }
    return NULL;
}

va_t get_oldest_tlbl1_address() {
    va_t oldest_address = 0;
    uint64_t oldest_time = UINT64_MAX;
    for (size_t i = 0; i < TLB_L1_SIZE; i++) {
        if (tlb_l1[i].valid && tlb_l1[i].last_access < oldest_time) {
            oldest_time = tlb_l1[i].last_access;
            oldest_address = tlb_l1[i].virtual_page_number;
        }
    }
    return oldest_address;
}

void remove_entry_L1(va_t virtual_page_number) {
    for (size_t i = 0; i < TLB_L1_SIZE; i++) {
        if (tlb_l1[i].valid && tlb_l1[i].virtual_page_number == virtual_page_number) {
            tlb_l1[i].valid = false;

            // Write back to DRAM if dirty
            if (tlb_l1[i].dirty) {
                pa_dram_t dram_address = tlb_l1[i].physical_page_number << PAGE_SIZE_BITS;
                tlb_l1[i].dirty = false;
                write_back_tlb_entry(dram_address);
            }

            return;
        }
    }
}
void tlbl1_add(va_t virtual_page_number, pa_dram_t physical_page_number, op_t op) {
    for (size_t i = 0; i < TLB_L1_SIZE; i++) {
        if (!tlb_l1[i].valid) {
            tlb_l1[i].valid = true;
            tlb_l1[i].dirty = (op == OP_WRITE);
            tlb_l1[i].last_access = get_time();
            tlb_l1[i].virtual_page_number = virtual_page_number;
            tlb_l1[i].physical_page_number = physical_page_number;
            return;
        }
    }

    // Handle full TLB
    va_t oldest_vpn = get_oldest_tlbl1_address();
    remove_entry_L1(oldest_vpn);
    tlbl1_add(virtual_page_number, physical_page_number, op);
}



void tlb_invalidate(va_t virtual_page_number) {
    increment_time(TLB_L1_LATENCY_NS);
    for (size_t i = 0; i < TLB_L1_SIZE; i++) {
        if (tlb_l1[i].valid && tlb_l1[i].virtual_page_number == virtual_page_number) {

            // If dirty, write back before invalidating
            if (tlb_l1[i].dirty) {
                pa_dram_t dram_address = tlb_l1[i].physical_page_number << PAGE_SIZE_BITS;
                write_back_tlb_entry(dram_address);

            }

            tlb_l1[i].valid = false;
            tlb_l1[i].dirty = false;

            return;
        }
    }
}


pa_dram_t tlb_translate(va_t virtual_address, op_t op) {
    increment_time(TLB_L1_LATENCY_NS);

    va_t vpn = (virtual_address >> PAGE_SIZE_BITS) & PAGE_INDEX_MASK;
    tlb_entry_t* entry = tlbl1_search(vpn, op);

    if (entry != NULL) {
        tlb_l1_hits++;
        va_t offset = virtual_address & PAGE_OFFSET_MASK;
        return (entry->physical_page_number << PAGE_SIZE_BITS) | offset;
    }

    pa_dram_t physical_address = page_table_translate(virtual_address, op);
    tlbl1_add(vpn, physical_address >> PAGE_SIZE_BITS, op);
    tlb_l1_misses++;
    return physical_address;
}
