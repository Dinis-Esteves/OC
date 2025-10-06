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


/* ABSTRACT TLB FUNCTIONS */

void set_page_dirty_l2(va_t virtual_page_number) {
    // Find the page in the page table and set its dirty bit
    for (size_t i = 0; i < TLB_L2_SIZE; i++) {
        if (tlb_l2[i].valid && tlb_l2[i].virtual_page_number == virtual_page_number) {
            tlb_l2[i].dirty = true;
            return;
        }
    }
}

va_t get_oldest_address_abs(tlb_entry_t* tlb, size_t tlb_size) {
    va_t oldest_address = 0;
    uint64_t oldest_time = UINT64_MAX;
    for (size_t i = 0; i < tlb_size; i++) {
        if (tlb[i].valid && tlb[i].last_access < oldest_time) {
            oldest_time = tlb[i].last_access;
            oldest_address = tlb[i].virtual_page_number;
        }
    }
    return oldest_address;
}

void remove_entry_abs(va_t virtual_page_number, tlb_entry_t* tlb, size_t tlb_size, int tlbn) {
    for (size_t i = 0; i < tlb_size; i++) {
        if (tlb[i].valid && tlb[i].virtual_page_number == virtual_page_number) {
            
            // case tlb2
            if (tlbn != 1 && tlb[i].dirty) {
                // Write back the dirty page
                write_back_tlb_entry(tlb[i].physical_page_number << PAGE_SIZE_BITS);
            }

            // case tlb1 only sets tlb2 page dirty bit
            if (tlbn == 1 && tlb[i].dirty) {
                set_page_dirty_l2(tlb[i].virtual_page_number);
            }

            tlb[i].valid = false;
            tlb[i].dirty = false;

            return;
        }
    }
}

void tlb_add_abs(va_t virtual_page_number, pa_dram_t physical_page_number, op_t op, tlb_entry_t* tlb, size_t tlb_size, int tlbn) {
    for (size_t i = 0; i < tlb_size; i++) {
        if (!tlb[i].valid) {
            tlb[i].valid = true;
            tlb[i].dirty = (op == OP_WRITE);
            tlb[i].last_access = get_time();
            tlb[i].virtual_page_number = virtual_page_number;
            tlb[i].physical_page_number = physical_page_number;
            return;
        }
    }

    // Handle full TLB
    va_t oldest_vpn = get_oldest_address_abs(tlb, tlb_size);
    remove_entry_abs(oldest_vpn, tlb, tlb_size, tlbn); // Assume tlb2 for eviction
    tlb_add_abs(virtual_page_number, physical_page_number, op, tlb, tlb_size, tlbn);
}


tlb_entry_t* tlb_search_abs(va_t virtual_page_number, op_t op, tlb_entry_t* tlb, size_t tlb_size) {
    for (size_t i = 0; i < tlb_size; i++) {
        if (tlb[i].valid && tlb[i].virtual_page_number == virtual_page_number) {
            if (op == OP_WRITE) {
                tlb[i].dirty = true;
            }
            tlb[i].last_access = get_time();
            return &tlb[i];
        }
    }
    return NULL;
}


/* TLB L1 Functions */

va_t get_oldest_tlbl1_address() {
    return get_oldest_address_abs(tlb_l1, TLB_L1_SIZE);
}

void remove_entry_L1(va_t virtual_page_number) {
    remove_entry_abs(virtual_page_number, tlb_l1, TLB_L1_SIZE, 1);
}

void tlbl1_add(va_t virtual_page_number, pa_dram_t physical_page_number, op_t op) {
    tlb_add_abs(virtual_page_number, physical_page_number, op, tlb_l1, TLB_L1_SIZE, 1);
}

tlb_entry_t* tlbl1_search(va_t virtual_page_number, op_t op) {
    return tlb_search_abs(virtual_page_number, op, tlb_l1, TLB_L1_SIZE);
}


/* TLB L2 Functions */

va_t get_oldest_tlbl2_address() {
    return get_oldest_address_abs(tlb_l2, TLB_L2_SIZE);
}

void remove_entry_L2(va_t virtual_page_number) {
    remove_entry_abs(virtual_page_number, tlb_l2, TLB_L2_SIZE, 2);
}

void tlbl2_add(va_t virtual_page_number, pa_dram_t physical_page_number, op_t op) {
    tlb_add_abs(virtual_page_number, physical_page_number, op, tlb_l2, TLB_L2_SIZE, 2);
}

tlb_entry_t* tlbl2_search(va_t virtual_page_number, op_t op) {
    return tlb_search_abs(virtual_page_number, op, tlb_l2, TLB_L2_SIZE);
}



/* Public TLB Functions */

void tlb_invalidate(va_t virtual_page_number) {
    increment_time(TLB_L1_LATENCY_NS);
    increment_time(TLB_L2_LATENCY_NS);

    // Invalidate in L1 TLB
    for (size_t i = 0; i < TLB_L1_SIZE; i++) {
        if (tlb_l1[i].valid && tlb_l1[i].virtual_page_number == virtual_page_number) {

            // If dirty, write back before invalidating
            if (tlb_l1[i].dirty) {
                set_page_dirty_l2(tlb_l1[i].virtual_page_number);
            }

            tlb_l1[i].valid = false;
            tlb_l1[i].dirty = false;
            tlb_l1_invalidations++;
        }
    }

    // Invalidate in L2 TLB
    for (size_t i = 0; i < TLB_L2_SIZE; i++) {
        if (tlb_l2[i].valid && tlb_l2[i].virtual_page_number == virtual_page_number) {

            // If dirty, write back before invalidating
            if (tlb_l2[i].dirty) {
                write_back_tlb_entry(tlb_l2[i].physical_page_number << PAGE_SIZE_BITS);
            }

            tlb_l2[i].valid = false;
            tlb_l2[i].dirty = false;
            tlb_l2_invalidations++;
        }
    }

}

pa_dram_t tlb_translate(va_t virtual_address, op_t op) {
    increment_time(TLB_L1_LATENCY_NS);
    va_t vpn = (virtual_address >> PAGE_SIZE_BITS) & PAGE_INDEX_MASK;

    // Check L1 TLB
    tlb_entry_t* entry = tlbl1_search(vpn, op);
    if (entry != NULL) {
        tlb_l1_hits++;
        va_t offset = virtual_address & PAGE_OFFSET_MASK;
        return (entry->physical_page_number << PAGE_SIZE_BITS) | offset;
    }

    // Miss in L1 TLB, check L2 TLB
    tlb_l1_misses++;
    increment_time(TLB_L2_LATENCY_NS);
    entry = tlbl2_search(vpn, op);
    if (entry != NULL) {
        tlb_l2_hits++;
        tlbl1_add(vpn, entry->physical_page_number, op); // add to L1 TLB
        va_t offset = virtual_address & PAGE_OFFSET_MASK;
        return (entry->physical_page_number << PAGE_SIZE_BITS) | offset;
    }

    // Miss in L2 TLB, access page table
    tlb_l2_misses++;
    pa_dram_t physical_address = page_table_translate(virtual_address, op);
    pa_dram_t ppn = physical_address >> PAGE_SIZE_BITS;
    tlbl2_add(vpn, ppn, op); // add to L2 TLB
    tlbl1_add(vpn, ppn, op); // add to L1 TLB
    return physical_address;
}
