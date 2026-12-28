#include <heapPage.hh>
#include <check.hh>

HeapPage::HeapPage(Page *page) { this->page = page; }
HeapPage::~HeapPage() {};

int16 HeapPage::slotPos(int16 slotNum) {
    return PAGE_SIZE - (slotNum + 1) * SLOT_SIZE;
}

Slot HeapPage::readSlot(int16 slotNum) {
    int16 pos = slotPos(slotNum);
    return Slot {
        page->readInt16(pos),
        page->readInt16(pos + sizeof(int16))
    };
}

void HeapPage::writeSlot(int16 slotNum, Slot s) {
    int16 pos = slotPos(slotNum);

    page->writeInt16(pos, s.offset);
    page->writeInt16(pos + sizeof(int16), s.length);
}

/* Place a DEAD_SLOT marker in a slot's length fieldds */
void HeapPage::markDead(int16 slotNum) {
    page->writeInt16(slotPos(slotNum) + sizeof(int16), DEAD_SLOT);
}

/* Returns if a slot is marked as dead */
bool HeapPage::isDeadSlot(int16 slotNum) {
    return (page->readInt16(slotPos(slotNum) + 2) == DEAD_SLOT);
}

/* init()
 *
 * pageid: id returned by allocatePage
 *
 * Initializes headers of a newly allocated page
 */
void HeapPage::init(pid pageid, tid tableid) {
    Header h{};
    
    h.pageid = pageid;
    h.prevPage = INVALID_PAGE;  /* Prev */
    h.nextPage = INVALID_PAGE;  /* Next */
    h.pageType = P_HEAP;        /* Page is a heap page */
    h.tableId = tableid;
    h.freePtr = HEADER_SIZE;    /* FreePtr- First record starts immediately after the header */
    h.slotCount = 0;            /* Slot Count */

    page->writeHeader(h);
}

/* getFreeSpace()
 *
 * Returns the total free space in the heap page. This includes fragmented
 * space between slots. If a slot if marked dead, the SLOT_SIZE is still
 * considered used space-but the deleted record it points to is now 
 * considered free space.
 * 
 * INVARIANT: This should equal the "direct space" AFTER a compact()
 */
int16 HeapPage::getFreeSpace() { 
    int16 numSlots = page->readSlotCount();
    int16 ret = PAGE_SIZE - HEADER_SIZE - (SLOT_SIZE * numSlots);

    // Subtract off live records
    for (int i = 0; i < numSlots; i++) {
        int16 length = readSlot(i).length;

        if (length != DEAD_SLOT) {
            ret -= length;
        }
    }

    return ret;
}

/* compact()
 *
 * Eliminates fragmented space between records, updating slot
 * offsets accordingly. Slots do not necessarily match record
 * order, so the compaction is performed in sorted offset order.
 */
void HeapPage::compact() {
    int16 numSlots = page->readSlotCount();

    int16 runningPtr = HEADER_SIZE;

    // Pair [slotid, Slot] and compact by sorted offset
    std::vector<std::pair<int16, Slot>> live;
    for (int i = 0; i < numSlots; i++) {
        live.push_back({i, readSlot(i)});
    }
    std::sort(live.begin(), live.end(), [](const auto &a, const auto &b)
             { return a.second.offset < b.second.offset; });
    

    for (auto &[id, s] : live) {
        /* Skip dead slots */ 
        if (s.length == DEAD_SLOT) { continue; }
        
        /* Move the current record to the running free space ptr spot */
        CHECK(runningPtr <= s.offset, "compact: record would overwrite an unmoved record");
        page->moveBytes(runningPtr, s.offset, s.length);

        /* Write back the new slot */
        s.offset = runningPtr;
        writeSlot(id, s);

        runningPtr += s.length;
    }
    
    page->writeFreePtr(runningPtr);
}

/* readRecord();
 *
 * slotNum: identifier of record to read
 * buf: caller provided buffer
 * bufLen: length of caller provided buffer
 * recLen: returned length of record
 *
 * Fills the caller's buffer with the record stored at <slotnum>
 * Returns the length of the record in recLen, no matter how many
 * bytes of the caller's buffer are filled.
 */
Status HeapPage::readRecord(int16 slotNum, byte *buf, int16 bufLen, int16 &recLen) {
    CHECK(buf != nullptr, "heapPage: tried to pass a nullptr buffer of length=(%d)", bufLen);

    int16 numSlots = page->readSlotCount();
    if (slotNum >= numSlots || slotNum < 0) { 
        return STATUS(Status::Code::InvalidSlot, "heapPage: Slot=(%d) out of bounds", slotNum); 
    }

    Slot s = readSlot(slotNum);
    if (s.length == DEAD_SLOT) { 
        return STATUS(Status::Code::EmptySlot, "heapPage: Tried to read dead slot=(%d)", slotNum); 
    }

    recLen = s.length;

    // Caller buffer too small
    if (bufLen < s.length) {
        return STATUS(Status::Code::BufferTooSmall, "heapPage: Caller buffer of size=(%d) too small for rec len=(%d)", 
                    bufLen, s.length);
    }

    page->readBytes(buf, s.offset, s.length);
    return Status();
}

/* insertRecord()
 *
 * rec: record of bytes to insert
 * len: length of rec in bytes
 * slotNum: pointer 
 *
 * Inserts a record into the heap page. Tries to insert at the freePtr,
 * or compacts if the free space allows. Otherwise returns error code.
 */
Status HeapPage::insertRecord(const byte *rec, int16 len, int16 &slotNum) {
    CHECK(rec != nullptr, "heapPage: Tried to insert null record of length=(%d)", len);
    CHECK(len >= 0, "heapPage: Tried to insert non-positive length=(%d) record", len);

    /* Request too large for ANY page */
    if (len > HeapPage::maxRecordSize()) {
        return STATUS(Status::Code::TooLarge, "heapPage: Record size=(%d) too large", len);
    }
    
    // TODO - could probably factor this out?
    int16 freePtr = page->readFreePtr();
    int16 numSlots = page->readSlotCount();

    /* Compute the actual "usable" space, which is the space between
       the live records and the end of the slot map */
    int16 directSpace = PAGE_SIZE - freePtr - (numSlots * SLOT_SIZE);
    int32 requiredSpace = len + SLOT_SIZE; 

    /* If we have enough space, straight insert. If we have enough total free
       space, vacuum page. Otherwise, the record is unfit for this page */
    if (directSpace >= requiredSpace) {
        page->writeBytes(rec, freePtr, len);
    }
    else if (getFreeSpace() >= requiredSpace) {
        compact(); /* Free ptr is updated */
        freePtr = page->readFreePtr();
        page->writeBytes(rec, freePtr, len);
    } 
    else { return STATUS(Status::Code::NoSpace, "No space found in page=(%d) for record length=(%d)", 
                        page->readPageID(), len); 
    }

    /* Write the new slot */
    slotNum = numSlots;
    Slot newSlot = { freePtr, len };
    writeSlot(slotNum, newSlot);

    /* Update header data */
    page->writeSlotCount(numSlots + 1);
    page->writeFreePtr(freePtr + len);

    return Status();
}

/* deleteRecord()
 *
 * slotNum: id of the slot to delete on this page
 *
 * Will mark a slot dead, and if that slot is the last one, will
 * reduce the slot number as much as possible.
 */
Status HeapPage::deleteRecord(int16 slotNum) {
    int16 numSlots = page->readSlotCount();
    if (slotNum >= numSlots || slotNum < 0) { 
        return STATUS(Status::Code::InvalidSlot, "heapPage: Slot=(%d) out of bounds", slotNum); 
    }

    Slot s = readSlot(slotNum);
    if (s.length == DEAD_SLOT) { 
        return STATUS(Status::Code::EmptySlot, "heapPage: Tried to read dead slot=(%d)", slotNum); 
    }

    markDead(slotNum);

    /* Remove as many dead slots at the end as we can */
    while (numSlots > 0 && isDeadSlot(numSlots - 1)) {
        numSlots--;
    }

    page->writeSlotCount(numSlots);

    /* Leave the free ptr stuff to the compaction algo so this stays simple... */

    return Status();
}

/* updateRecord()
 *
 * slotNum: number of the slot to be updated
 * rec: buffer of bytes to update with
 * recLen: number of bytes in buf
 * 
 * Attempts to update a record N within a page. If the length of the old
 * record matches or is shorter it will be overwritten in place (and still 
 * return slot num), and if too long, will attempt to reinsert into page.
 * Otherwise return corresponding error. Does not create a new slot, only
 * moves the bytes.
 */
Status HeapPage::updateRecord(int16 slotNum, const byte *rec, int16 recLen) {
    CHECK(rec != nullptr, "heapPage: Tried to update null record of length=(%d)", recLen);
    CHECK(recLen >= 0, "heapPage:Tried to update non-positive length=(%d) record", recLen);

    int16 numSlots = page->readSlotCount();
    if (slotNum >= numSlots || slotNum < 0) { 
        return STATUS(Status::Code::InvalidSlot, "heapPage: Slot=(%d) out of bounds", slotNum); 
    }
    if (isDeadSlot(slotNum)) { 
        return STATUS(Status::Code::EmptySlot, "heapPage: Tried to read dead slot=(%d)", slotNum); 
    }

    Slot s = readSlot(slotNum);
    int16 freePtr = page->readFreePtr();
    
    if (recLen <= s.length) {
        /* Case 1: New is equal or lesser to existing, directly insert */
        page->writeBytes(rec, s.offset, recLen);
    }
    else { 
        /* Case 2: New is bigger than existing */
        if (recLen > getFreeSpace() + s.length) { return STATUS(Status::Code::NoSpace, "heapPage: No space in page"); }

        int16 directSpace = PAGE_SIZE - freePtr - (numSlots * SLOT_SIZE);

        // Compact if needed
        if (recLen > directSpace) { 
            markDead(slotNum); // need to reclaim the slot
            compact();
            freePtr = page->readFreePtr();
        }

        s.offset = freePtr;

        page->writeBytes(rec, freePtr, recLen);
        page->writeFreePtr(freePtr + recLen);
    }

    s.length = recLen;
    writeSlot(slotNum, s);

    return Status();
}

/* Prints formatted heap page contents */
void HeapPage::dump() {
    printf("DUMPING HEAP PAGE:\n===================\n");
    printf("Header: \n"
        "Page ID: %d\n"
        "Prev Page ID: %d\n"
        "Next Page ID: %d\n"
        "Page Type: %d\n"
        "Table ID: %d\n"
        "Free Pointer: %d\n"
        "Slot Count: %d\n", 
        page->readPageID(), page->readPrevID(), page->readNextID(), page->readPageType(),
        page->readTableId(), page->readFreePtr(), page->readSlotCount());

    printf("Printing Slots And Records:\n===================\n");
    for (int i = 0; i < page->readSlotCount(); i++) {
        Slot s = readSlot(i);
        printf("Slot %d: Offset %d Length %d\n", i, s.offset, s.length);
        byte rec[4096];
        int16 recLen;
        readRecord(i, rec, 4096, recLen);
        rec[recLen] = '\0';
        printf("Record with length %d: %s\n", recLen, rec);
    }
}