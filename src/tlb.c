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


/* ABSTRACT TLB OPERATION FUNCTIONS */

/*
* Searches for a entry in the given TLB.
* Arguments:
* - virtual_page_number: The virtual page number to search for.
* - op: The operation type (read or write).
* - tlb: The TLB array to search in.
* - tlb_size: The size of the TLB array.
*/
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

/*
* Sets the dirty bit of a TLB entry if it exists in the given TLB.
* Arguments:
* - virtual_page_number: The virtual page number to search for.
* - tlb: The TLB array to search in.
* - tlb_size: The size of the TLB array.
*/
void set_page_dirty_abs(va_t virtual_page_number, tlb_entry_t* tlb, size_t tlb_size) {
    for (size_t i = 0; i < tlb_size; i++) {
        if (tlb[i].valid && tlb[i].virtual_page_number == virtual_page_number) {
            tlb[i].dirty = true;
            return;
        }
    }
}

/*
* Returns the virtual page number of the oldest entry in the given TLB.
* Arguments:
* - tlb: The TLB array to search in.
* - tlb_size: The size of the TLB array.
*/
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

/*
* Removes a TLB entry if it exists in the given TLB.
* Arguments:
* - virtual_page_number: The virtual page number to search for.
* - tlb: The TLB array to search in.
* - tlb_size: The size of the TLB array.
* Returns true if an entry was removed and false otherwise.
*/
bool remove_entry_abs(va_t virtual_page_number, tlb_entry_t* tlb, size_t tlb_size) {
    for (size_t i = 0; i < tlb_size; i++) {
        if (tlb[i].valid && tlb[i].virtual_page_number == virtual_page_number) {
            
            if (tlb[i].dirty) {
                // check if l1 or l2 and handle accordingly
                if (tlb_size != TLB_L1_SIZE) {
                    write_back_tlb_entry(tlb[i].physical_page_number << PAGE_SIZE_BITS);
                } else {

                    // finds the page in L2
                    if (tlb_search_abs(tlb[i].virtual_page_number, OP_WRITE, tlb_l2, TLB_L2_SIZE) != NULL) {
                        set_page_dirty_abs(tlb[i].virtual_page_number, tlb_l2, TLB_L2_SIZE);
                    }
                    // If the page is not in L2, write it back to memory
                    else {
                        write_back_tlb_entry(tlb[i].physical_page_number << PAGE_SIZE_BITS);
                    }
                }
            }

            tlb[i].valid = false;
            tlb[i].dirty = false;

            return true;
        }
    }
    return false;
}

/*
* Adds a TLB entry to the given TLB, evicting the oldest entry if necessary.
* Arguments:
* - virtual_page_number: The virtual page number to add.
* - physical_page_number: The physical page number to add.
* - op: The operation type (read or write).
* - tlb: The TLB array to add to.
* - tlb_size: The size of the TLB array.
*/
void tlb_add_abs(va_t virtual_page_number, pa_dram_t physical_page_number, op_t op, tlb_entry_t* tlb, size_t tlb_size) {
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
    remove_entry_abs(oldest_vpn, tlb, tlb_size); 
    tlb_add_abs(virtual_page_number, physical_page_number, op, tlb, tlb_size);
}

/* Public TLB Functions */

void tlb_invalidate(va_t virtual_page_number) {
    increment_time(TLB_L1_LATENCY_NS);
    increment_time(TLB_L2_LATENCY_NS);

    // Invalidate in L1 TLB
    if (remove_entry_abs(virtual_page_number, tlb_l1, TLB_L1_SIZE)) {
        tlb_l1_invalidations++;
    }

    // Invalidate in L2 TLB
    if (remove_entry_abs(virtual_page_number, tlb_l2, TLB_L2_SIZE)) {
        tlb_l2_invalidations++;
    }

}

pa_dram_t tlb_translate(va_t virtual_address, op_t op) {
    increment_time(TLB_L1_LATENCY_NS);
    va_t vpn = (virtual_address >> PAGE_SIZE_BITS) & PAGE_INDEX_MASK;

    // Check L1 TLB
    tlb_entry_t* entry = tlb_search_abs(vpn, op, tlb_l1, TLB_L1_SIZE);
    if (entry != NULL) {
        tlb_l1_hits++;
        va_t offset = virtual_address & PAGE_OFFSET_MASK;
        return (entry->physical_page_number << PAGE_SIZE_BITS) | offset;
    }

    // Miss in L1 TLB, check L2 TLB
    tlb_l1_misses++;
    increment_time(TLB_L2_LATENCY_NS);
    entry = tlb_search_abs(vpn, op, tlb_l2, TLB_L2_SIZE);
    if (entry != NULL) {
        tlb_l2_hits++;
        tlb_add_abs(vpn, entry->physical_page_number, op, tlb_l1, TLB_L1_SIZE); // promote to L1 TLB
        va_t offset = virtual_address & PAGE_OFFSET_MASK;
        return (entry->physical_page_number << PAGE_SIZE_BITS) | offset;
    }

    // Miss in L2 TLB, access page table
    tlb_l2_misses++;
    pa_dram_t physical_address = page_table_translate(virtual_address, op);
    pa_dram_t ppn = physical_address >> PAGE_SIZE_BITS;
    tlb_add_abs(vpn, ppn, op, tlb_l2, TLB_L2_SIZE); // add entry to L2 TLB
    tlb_add_abs(vpn, ppn, op, tlb_l1, TLB_L1_SIZE); // add entry to L1 TLB
    return physical_address;
}
