#pragma once

#include <page.hh>
#include <status.hh>
#include <typedefs.hh>

#include <vector>
#include <utility>
#include <algorithm>

/* A Slot is 4 bytes, containing:
 * - A pointer to the record
 * - The length of the record
 *
 * Slots grow from the bottom up of the page, beginning from slot
 * 0 up to slot n - 1. They are added when a record is added. When a
 * record is deleted, slots are marked dead (DEAD_SLOT = -1) in the
 * length field (reserved for states) and the slot memory becomes junk.
 */
struct Slot {
    int16 offset;
    int16 length;
};

constexpr int16 SLOT_SIZE = sizeof(struct Slot);
constexpr int16 DEAD_SLOT = -1;

constexpr tid INVALID_TABLE = -1;

/* HeapPage
 *
 * A HeapPage is a view over a page that is owned by the buffer. A
 * HeapPage manages the reads and writes of records and their slots.
 * 
 * Pages are laid out as such
 *
 * TOTAL SPACE: PAGE_SIZE
 * 
 * HEADER (HEADER_SIZE)
 * RECORD 0, RECORD 1, RECORD 2...
 * -> free space <-
 * SLOT n-1, SLOT n-2, ... , SLOT 0 (SLOT_SIZE, grows backwards)
 */
class HeapPage {
public:
    Page *page;

    HeapPage(Page *page);
    ~HeapPage();

    static constexpr int16 maxRecordSize() {
        return PAGE_SIZE - HEADER_SIZE - SLOT_SIZE;
    };

    int16 slotPos(int16 slotNum);
    Slot readSlot(int16 slotNum);
    void writeSlot(int16 slotNum, Slot s);
    void markDead(int16 slotNum);
    bool isDeadSlot(int16 slotNum);

    void init(pid pageid, tid tableid);
    int16 getFreeSpace();
    int16 getDirectSpace();
    void compact();
    Status readRecord(int16 slotNum, byte *buf, int16 bufLen, int16 &recLen);
    Status insertRecord(const byte *rec, int16 len, int16 &slotNum);
    Status deleteRecord(int16 slotNum);
    Status updateRecord(int16 slotNum, const byte *rec, int16 recLen);

    void dump();
};
