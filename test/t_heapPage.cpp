#include <simpledb.hh>

/* Test read/write of Slots */
void testSlots() {
    Page p;
    HeapPage hp(&p);
    hp.init(0);

    /* read/write Slot */
    Slot w0 = {HEADER_SIZE, 5};
    Slot w1 = {HEADER_SIZE + 5, 5};
    Slot w2 = {HEADER_SIZE + 10, 256};

    hp.writeSlot(0, w0);
    hp.writeSlot(1, w1);
    hp.writeSlot(2, w2);

    assert(p.readInt16(PAGE_SIZE - 4) == HEADER_SIZE 
        && p.readInt16(PAGE_SIZE - 2) == 5);
    
    Slot r1 = hp.readSlot(0);
    Slot r2 = hp.readSlot(1);
    Slot r3 = hp.readSlot(2);

    assert(r1.offset == w0.offset && r1.length == w0.length);
    assert(r2.offset == w1.offset && r2.length == w1.length);
    assert(r3.offset == w2.offset && r3.length == w2.length);

    /* Mark Dead */
    hp.markDead(1);
    Slot d = hp.readSlot(1);
    assert(d.length == DEAD_SLOT);
}

/* Verifies that free space correctly computes with active slots */
void testFreeSpace() {
    Page p;
    HeapPage hp(&p);
    hp.init(0);

    Slot w0 = {HEADER_SIZE, 5};
    hp.writeSlot(0, w0);
    p.writeSlotCount(1);

    // At this point, we should have page - header - 4 (slot) - 5 (record)
    assert(hp.getFreeSpace() == (PAGE_SIZE - HEADER_SIZE - SLOT_SIZE - (5)));

    // Write two more slots, verify size again
    Slot w1 = {HEADER_SIZE + 5, 10};
    Slot w2 = {HEADER_SIZE + 15, 10};
    hp.writeSlot(1, w1);
    hp.writeSlot(2, w2);
    p.writeSlotCount(3);

    assert(hp.getFreeSpace() == (PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * 3) - (5 + 10 + 10)));

    // Slot is in the middle of others; so slot count doesn't change when marked dead 
    hp.markDead(1);
    assert(hp.getFreeSpace() == (PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * 3) - (5 + 10)));

    hp.markDead(0);
    assert(hp.getFreeSpace() == (PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * 3) - (10)));
}

/* Test writing 3 records, removing middle one with compact */
void testCompact() {
    Page p;
    HeapPage hp(&p);
    hp.init(0);

    // 10 + 15 + 20 = 45 bytes used
    Slot w0 = {HEADER_SIZE, 10};
    Slot w1 = {HEADER_SIZE + 10, 15};
    Slot w2 = {HEADER_SIZE + 25, 20};

    hp.writeSlot(0, w0);
    p.writeBytes((const byte *) "0123456789", HEADER_SIZE, 10);
    hp.writeSlot(1, w1);
    p.writeBytes((const byte *) "012345678912345", HEADER_SIZE + 10, 15);
    hp.writeSlot(2, w2);
    p.writeBytes((const byte *) "01234567890123456789", HEADER_SIZE + 25, 20);

    p.writeSlotCount(3);
    p.writeFreePtr(HEADER_SIZE + 45);

    // Total free space
    assert(hp.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * 3) - 45);

    // Should equal direct free space as well
    assert(hp.getFreeSpace() == PAGE_SIZE - p.readFreePtr() - (SLOT_SIZE * 3));

    // Remove middle
    hp.markDead(1);
    assert(hp.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * 3) - 30);

    // COMPACT
    hp.compact();

    // First, check that the second record (15 bytes) got replaced
    // with the third record (20 bytes)
    byte compact[20] = {0};
    p.readBytes(compact, HEADER_SIZE + 10, 20);
    assert(!memcmp(compact, "01234567890123456789", 20));

    // Total free space should be the same
    assert(hp.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * 3) - 30);

    // But direct space should increase by 15
    assert(hp.getFreeSpace() == PAGE_SIZE - p.readFreePtr() - (SLOT_SIZE * 3));

    // Check slot correctness
    assert(hp.readSlot(0).offset == HEADER_SIZE && hp.readSlot(0).length == 10);
    assert(hp.readSlot(1).length == DEAD_SLOT);
    assert(hp.readSlot(2).offset == HEADER_SIZE + 10 && hp.readSlot(2).length == 20);
}

/* Compact, but the slot mappings don't match record mapping */
void testCompactUnordered() {
    Page p;
    HeapPage hp(&p);
    hp.init(0);

    // Slots are stored in reverse order
    Slot w0 = {HEADER_SIZE + 25, 10};
    Slot w1 = {HEADER_SIZE + 15, DEAD_SLOT};
    Slot w2 = {HEADER_SIZE, 15};

    hp.writeSlot(0, w0);
    p.writeBytes((const byte *) "AAAAAAAAAA", HEADER_SIZE + 25, 10);
    hp.writeSlot(1, w1); // 10 byte hole
    hp.writeSlot(2, w2);
    p.writeBytes((const byte *) "BBBBBBBBBBBBBBB", HEADER_SIZE, 15);

    p.writeSlotCount(3);
    p.writeFreePtr(HEADER_SIZE + 35);

    // COMPACT
    hp.compact();
    
    /* 0 slides down to 1 */
    Slot r0 = hp.readSlot(0);
    assert(r0.offset == HEADER_SIZE + 15 && r0.length == 10);
    byte buf0[10];
    p.readBytes(buf0, r0.offset, r0.length);
    assert(!memcmp(buf0, "AAAAAAAAAA", 10));

    /* 1 is unchanged */
    Slot r1 = hp.readSlot(1);
    assert(r1.length == DEAD_SLOT);

    /* 2 stays at the bottom */
    Slot r2 = hp.readSlot(2);
    assert(r2.offset == HEADER_SIZE && r2.length == 15);
    byte buf2[15];
    p.readBytes(buf2, r2.offset, 15);
    assert(!memcmp(buf2, "BBBBBBBBBBBBBBB", 15));
    
    assert(p.readSlotCount() == 3);
    assert(p.readFreePtr() == HEADER_SIZE + 25); // slides down the 10
}

/* Write records and verify that reads come back the same */
void testReadRecord() {
    Page p;
    HeapPage hp(&p);
    // Set up slots
    Slot w0 = {HEADER_SIZE, 10};
    p.writeBytes((const byte *) "AAAAAAAAAA", HEADER_SIZE, 10);
    Slot w1 = {HEADER_SIZE + 10, 15};
    Slot w2 = {HEADER_SIZE + 25, 20};

    // Param check
    int16 out = 0;
    EXPECT_ABORT(hp.readRecord(0, nullptr, 16, out));

    // Ask for invalid slots, greater than slot or negative
    byte buf[256] = {0};
    assert(hp.readRecord(1, buf, 256, out) == HeapPageStatus::InvalidSlot);
    assert(hp.readRecord(-1, buf, 256, out) == HeapPageStatus::InvalidSlot);

    // Dead slot read
    hp.writeSlot(0, w0);
    hp.writeSlot(1, w1);
    hp.writeSlot(2, w2);
    p.writeSlotCount(2);
    p.writeFreePtr(HEADER_SIZE + 45);

    hp.markDead(1);
    assert(hp.readRecord(1, buf, 256, out) == HeapPageStatus::EmptySlot);

    // Buffer too small case, still assigns out length
    byte small[1] = {0};
    assert(hp.readRecord(0, small, 1, out) == HeapPageStatus::BufferTooSmall);
    assert(out == 10);

    // Enough space, now copies into buffer
    byte enough[256] = {0};
    assert(hp.readRecord(0, enough, 256, out) == HeapPageStatus::OK);
    assert(out == 10);
    assert(!memcmp(enough, p.data + HEADER_SIZE, 10));
}

/* Test inserting records and maintaining byte order */
void testInsert() {
    byte rec1[] = "TestRecord1";
    byte rec2[] = "TestRecord2";
    byte rec3[] = "TestRecord3";
    int16 len = strlen((const char *) rec1); 

    Page p;
    HeapPage hp(&p);
    hp.init(0);

    // Static Error Checks
    byte err[256] = {0};
    int16 errSlot = 0;
    EXPECT_ABORT(hp.insertRecord(nullptr, 256, errSlot)); // nullptr case
    EXPECT_ABORT(hp.insertRecord(err, 0, errSlot)); 
    EXPECT_ABORT(hp.insertRecord(err, -100, errSlot)); 


    // Single insertion test
    int16 slot;
    assert(hp.insertRecord(rec1, strlen((const char *) rec1), slot) == HeapPageStatus::OK);

    assert(p.readFreePtr() == HEADER_SIZE + len);
    assert(hp.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - len - SLOT_SIZE);
    assert(p.readSlotCount() == 1);

    // One more
    assert(hp.insertRecord(rec1, strlen((const char *) rec2), slot) == HeapPageStatus::OK);

    assert(p.readFreePtr() == HEADER_SIZE + (len * 2));
    assert(hp.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - 2 * (len + SLOT_SIZE));
    assert(p.readSlotCount() == 2);

    // Too Large
    assert(hp.insertRecord(rec1, 10000, slot) == HeapPageStatus::TooLarge);

    // No space - try to insert a record 1 slot too big
    int16 tooBig = PAGE_SIZE - HEADER_SIZE - (2 * len) - (SLOT_SIZE * (p.readSlotCount() + 1)) + 1;
    assert(hp.insertRecord(rec2, tooBig, slot) == HeapPageStatus::NoSpace);

    // Add another, delete middle, create space with compact, then insert the one that doesn't fit
    assert(hp.insertRecord(rec3, strlen((const char *) rec3), slot) == HeapPageStatus::OK);
    assert(p.readFreePtr() == HEADER_SIZE + (len * 3));
    assert(hp.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - 3 * (len + SLOT_SIZE));
    assert(p.readSlotCount() == 3);
    hp.markDead(1);

    int16 needsCompact = PAGE_SIZE - HEADER_SIZE - (2 * len) - (SLOT_SIZE * (p.readSlotCount() + 1));

    byte big[PAGE_SIZE] = {0};
    assert(hp.insertRecord(big, needsCompact, slot) == HeapPageStatus::OK);
    assert(slot == 3);
    assert(hp.getFreeSpace() == 0);
    assert(p.readFreePtr() == HEADER_SIZE + (2 * len) + needsCompact);
}

void testDeleteRecord() {
    /* Error Coverage */
    Page errPage;
    HeapPage errHp(&errPage);
    // Invalid Slot
    errPage.writeSlotCount(5);
    assert(errHp.deleteRecord(-1) == HeapPageStatus::InvalidSlot);
    assert(errHp.deleteRecord(5) == HeapPageStatus::InvalidSlot);
    // Empty Slot
    errHp.markDead(2);
    assert(errHp.deleteRecord(2) == HeapPageStatus::EmptySlot);

    /* Test Delete a middle, then chain remove from end cap */
    Page p;
    HeapPage hp(&p);

    int16 s;
    hp.insertRecord((const byte *) "abcde12345", 10, s); // 0
    hp.insertRecord((const byte *) "fghij67890", 10, s); // 1
    hp.insertRecord((const byte *) "acegi13579", 10, s); // 2

    assert(hp.deleteRecord(1) == HeapPageStatus::OK);
    assert(p.readSlotCount() == 3); // middle removal, no change
    assert(hp.deleteRecord(0) == HeapPageStatus::OK);
    assert(p.readSlotCount() == 3); // first removal, no change
    // kill 2, should chain to zero and free all slot
    assert(hp.deleteRecord(2) == HeapPageStatus::OK);
    assert(p.readSlotCount() == 0);

    //idempotent
    assert(hp.deleteRecord(2) == HeapPageStatus::InvalidSlot);
}

void testUpdateRecord() {
    // Static Error Checks
    Page errPage;
    HeapPage errHp(&errPage);

    byte buf[10] = {0};
    EXPECT_ABORT(errHp.updateRecord(1, nullptr, 10));
    EXPECT_ABORT(errHp.updateRecord(1, buf, -1));

    Page p;
    HeapPage hp(&p);
    hp.init(0);
    int16 s;
    assert(hp.insertRecord((const byte *) "abcde12345", 10, s) == HeapPageStatus::OK); // 0
    assert(hp.insertRecord((const byte *) "fghij67890", 10, s) == HeapPageStatus::OK); // 1
    assert(hp.insertRecord((const byte *) "acegi13579", 10, s) == HeapPageStatus::OK); // 2

    // Update in place equal
    assert(hp.updateRecord(0, (const byte *) "aaaaabbbbb", 10) == HeapPageStatus::OK);
    byte res[10] = {0};
    int16 rec1;
    hp.readRecord(0, res, 10, rec1);
    assert(!memcmp(res, "aaaaabbbbb", 10));

    assert(hp.readSlot(0).offset == HEADER_SIZE);
    assert(hp.readSlot(0).length == 10);


    // Update in place shorter
    hp.updateRecord(1, (const byte *) "12345678", 8);
    
    byte result[8] = {0};
    int16 rec;
    hp.readRecord(1, result, 8, rec);
    assert(!memcmp(result, "12345678", 8));

    assert(hp.readSlot(1).offset == HEADER_SIZE + 10);
    assert(hp.readSlot(1).length == 8);

    assert(p.readFreePtr() == HEADER_SIZE + 30); // Not move free ptr

    // Update direct space - Slot 0 changes from 10 to 20
    // and is forced to insert at freePtr, no compaction needed.
    const byte *grown = (const byte *) "AAAAAAAAAABBBBBBBBBB";
    assert(hp.updateRecord(0, grown, 20) == HeapPageStatus::OK);

    assert(hp.readSlot(0).offset == HEADER_SIZE + 30);
    assert(hp.readSlot(0).length == 20);
    assert(p.readFreePtr() == HEADER_SIZE + 50);
    assert(p.readSlotCount() == 3);

    byte res20[20] = {0};
    int16 len20;
    assert(hp.readRecord(0, res20, 20, len20) == HeapPageStatus::OK);
    assert(len20 == 20 && !memcmp(res20, grown, 20));

    // others are untouched
    assert(hp.readSlot(1).offset == HEADER_SIZE + 10);
    assert(hp.readSlot(2).offset == HEADER_SIZE + 20);

    // Update with compact
    // Live now: slot 1 (8) + slot 2 (10) + slot 0 (20) = 38
    int16 total = hp.getFreeSpace();
    int16 maxLen = total + 10;
    int16 gap = PAGE_SIZE - p.readFreePtr() - SLOT_SIZE * p.readSlotCount();
    assert(maxLen > gap);

    byte big[PAGE_SIZE];
    memset(big, 'Z', sizeof(big));

    // one too many
    assert(hp.updateRecord(2, big, maxLen + 1) == HeapPageStatus::NoSpace);
    byte res10[10] = {0};
    int16 len10;
    assert(hp.readRecord(2, res10, 10, len10) == HeapPageStatus::OK);
    assert(len10 == 10 && !memcmp(res10, "acegi13579", 10));

    // exactly max
    assert(hp.updateRecord(2, big, maxLen) == HeapPageStatus::OK);

    // compaction
    assert(hp.readSlot(1).offset == HEADER_SIZE);
    assert(hp.readSlot(0).offset == HEADER_SIZE + 8);
    assert(hp.readSlot(2).offset == HEADER_SIZE + 28);
    assert(hp.readSlot(2).length == maxLen);
    assert(p.readSlotCount() == 3);
    assert(hp.getFreeSpace() == 0);

    // records are correct
    byte bigOut[PAGE_SIZE];
    int16 bigLen;
    assert(hp.readRecord(2, bigOut, PAGE_SIZE, bigLen) == HeapPageStatus::OK);
    assert(bigLen == maxLen && !memcmp(bigOut, big, maxLen));

    assert(hp.readRecord(0, res20, 20, len20) == HeapPageStatus::OK);
    assert(!memcmp(res20, grown, 20));

    byte res8[8] = {0};
    int16 len8;
    assert(hp.readRecord(1, res8, 8, len8) == HeapPageStatus::OK);
    assert(len8 == 8 && !memcmp(res8, "12345678", 8));
}

int main() {
    testSlots();
    testFreeSpace();
    testCompact();
    testCompactUnordered();
    testReadRecord();
    testInsert();
    testDeleteRecord();
    testUpdateRecord();
}