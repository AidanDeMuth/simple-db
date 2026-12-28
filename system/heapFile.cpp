#include <heapFile.hh>
#include <check.hh>
#include <status.hh>

HeapFile::HeapFile(pid startPage, tid tableId, Buffer &buffer) : startPage(startPage), tableId(tableId), buffer(buffer) { }
HeapFile::~HeapFile() {};

/* createHeap()
 *
 * buffer: reference of a buffer to cache newly allocated page
 * tableId: table ID to assign allocated page
 * outPage: starting page of heap file ID
 * 
 * Allocates a starting page with this table id and hands back the page id
 */
/* static */ Status HeapFile::createHeap(Buffer &buffer, tid tableId, pid &outPage) {
    pid pageId;

    /* If this fails, nothing is pinned so we are good :) */
    PinnedPage pp = PinnedPage::newPage(&buffer, pageId);
    Status s = pp.getStatus();
    if (!s.ok()) { return ADD_FRAME(s, s.getCode(), "Failed to create heap file with id %d", tableId); }

    HeapPage hp(pp.getPage());
    hp.init(pageId, tableId);
    pp.markDirty();

    outPage = pageId;

    return Status();
}


/* readRecord() 
 *
 * RID: record ID to read
 * buf: caller buffer
 * bufLen: length of caller buffer
 * recLen: length of record returned 
 * 
 * Reads a record from the heap file. On failure, reports that the
 * record cannot be found.
 */
Status HeapFile::readRecord(RID rid, byte *buf, int16 bufLen, int16 &recLen) {
    CHECK(buf != nullptr, "heapFile: buf is a nullptr");

    PinnedPage pp(&buffer, Key(rid.pageId));
    Status tryPin = pp.getStatus();
    if (!tryPin.ok()) { 
        return ADD_FRAME(tryPin, Status::Code::NotFound, "heapFile: Failed to pin record with RID=(%d, %d)",
                            rid.pageId, rid.slotNum); 
    }

    // Page must belong to THIS Heap File
    Page *page = pp.getPage();
    HeapPage hp(page);
    if (page->readTableId() != this->tableId || page->readPageType() != P_HEAP) {
        return STATUS(Status::Code::NotFound, "heapFile: Page %d doesn't belong to table %d", rid.pageId, tableId);
    }

    // Try to extract a record using a HeapPage
    Status hps = hp.readRecord(rid.slotNum, buf, bufLen, recLen);
    if (!hps.ok()) { 
        return ADD_FRAME(hps, Status::Code::NotFound, "heapFile: Failed to read RID=(%d, %d)",
                            rid.pageId, rid.slotNum); 
    }

    return Status();
}

/* allocAndLink() 
 *
 * curr: End of chain, currently pinned page
 * rec/len/rid: inserted on new alloc page
 * 
 * Links a newly allocated page after the sent one.
 */
Status HeapFile::allocAndLink(PinnedPage &curr, const byte *rec, int16 len, RID &rid) {
    Page *p = curr.getPage();
    CHECK(p->readNextID() == INVALID_PAGE, "heapFile: called on non-tail page %d", p->readPageID());
    CHECK(p->readTableId() == tableId, "heapFile: got caller table %d but expected %d", p->readTableId(), tableId);

    // Allocate a new page
    pid newId;
    PinnedPage newPage = PinnedPage::newPage(&buffer, newId);
    Status s = newPage.getStatus();
    if (!s.ok()) { return ADD_FRAME(s, s.getCode(), "Failed to pin new page"); }

    // Now have a page- format and insert the record
    HeapPage newHP(newPage.getPage());
    newHP.init(newId, tableId);

    int16 newSlot;
    CHECK(newHP.insertRecord(rec, len, newSlot).ok(), "Failed to insert record in new page %d", newId);

    // Add to table linked list
    p->writeNextID(newId);
    newPage.getPage()->writePrevID(p->readPageID());
    
    curr.markDirty();
    newPage.markDirty();

    // Set the new ID
    rid = { newId, newSlot };

    return Status();
}

/* insertRecord()
 *
 * rec: record to insert
 * len: length of record
 * RID: rid of where the record was inserted
 * 
 * Inserts a record into the heap page
 */
Status HeapFile::insertRecord(const byte *rec, int16 len, RID &rid) {
    CHECK(rec != nullptr, "heapFile: Tried to insert null record with caller length %d", len);
    CHECK(len >= 0, "heapFile: Tried to insert non-positive length %d record", len);

    // 1: Record can't fit on ANY page in a heapfile
    if (len > HeapPage::maxRecordSize()) { 
        return STATUS(Status::Code::TooLarge, "heapFile: Record too large=(%d) for heap file", len); 
    }

    // 2: walk starting page to end looking for a place to insert
    // Later: spacemap
    pid itr = this->startPage;
    while (true) {
        // Fetch current page
        PinnedPage currPage(&buffer, Key(itr));
        Status currPin = currPage.getStatus();

        CHECK(!currPin.is(Status::Code::InvalidPage), "heapFile: page %d links outside of table %d", itr, tableId);
        if (!currPin.ok()) { return ADD_FRAME(currPin, currPin.getCode(), "heapFile: failed to insert record in page %d", itr); }

        // Try an insert into the current page
        int16 slotNum;
        Page *p = currPage.getPage();
        HeapPage hp(p);
        Status insert = hp.insertRecord(rec, len, slotNum);
        pid next = p->readNextID();

        // If this insert worked, we area done
        if (insert.ok()) {
            rid = {itr, slotNum};
            currPage.markDirty();
            return Status();
        }
        
        if (!insert.is(Status::Code::NoSpace)) {
            return ADD_FRAME(insert, insert.getCode(), "heapFile: failed to insert record to page %d", itr);
        }

        // No space at the end of the heap- allocate and extend by a page
        if (next == INVALID_PAGE) { 
            return allocAndLink(currPage, rec, len, rid);
        }

        itr = next;
    }

    // Strongly dislike the loop being the only escape...
}

/* deleteRecord()
 *
 * rid: record id of record to be removed
 * 
 * Deletes a record from the heap file.
 */
Status HeapFile::deleteRecord(RID rid) {
    // Validate heap page identity
    PinnedPage pp(&buffer, Key(rid.pageId));
    Status pinStatus = pp.getStatus();

    if (pinStatus.is(Status::Code::InvalidPage)) { 
        return ADD_FRAME(pinStatus, Status::Code::NotFound, "heapFile: Failed to delete record RID=(%d, %d)",
                        rid.pageId, rid.slotNum); 
    }
    else if (!pinStatus.ok()) { 
        return ADD_FRAME(pinStatus, pinStatus.getCode(), "heapFile: Failed to delete record RID=(%d, %d)",
                        rid.pageId, rid.slotNum); 
    }

    // Check that we have a matching heap page
    Page *page = pp.getPage();
    if (page->readTableId() != tableId || page->readPageType() != P_HEAP) {
        return STATUS(Status::Code::NotFound, "heapFile: Page %d does not belong to table %d",
                        rid.pageId, tableId);
    }

    // Validate slot id
    HeapPage hp(page);
    Status remove = hp.deleteRecord(rid.slotNum);
    if (remove.is(Status::Code::InvalidSlot) || remove.is(Status::Code::EmptySlot)) {
        return ADD_FRAME(remove, Status::Code::NotFound, "heapFile: Failed to delete RID=(%d, %d)",
                            rid.pageId, rid.slotNum);
    }
    else if (!remove.ok()) {
        return ADD_FRAME(remove, remove.getCode(), "heapFile: Failed to delete RID=(%d, %d)",
                            rid.pageId, rid.slotNum);
    }

    // Success, so we can mark dirty 
    pp.markDirty();

    return Status();
}

/* updateRecord()
 *
 * rid: RID to change
 * rec: updated record
 * len: length of record
 * outRID: new RID of updated record
 * 
 * Updates a record given an RID. Returns the new RID of the record
 * if it moves pages. Caller should use outRID regardless.
 */
Status HeapFile::updateRecord(RID rid, const byte *rec, int16 len, RID &outRID) {
    CHECK(rec != nullptr, "heapFile: Tried to update RID=(%d, %d) with null record",
        rid.pageId, rid.slotNum);
    CHECK(len >= 0, "heapFile: Tried to update RID=(%d, %d) wit non-positive=(%d) length record", 
        rid.pageId, rid.slotNum, len);

    // Too big for ANY page
    if (len > HeapPage::maxRecordSize()) { 
        return STATUS(Status::Code::TooLarge, "heapFile: record too large=(%d) for any page!", len); 
    }

    // First try a same-page update
    PinnedPage old(&buffer, Key(rid.pageId));
    Status s = old.getStatus();
    if (!s.ok()) { return ADD_FRAME(s, Status::Code::NotFound, "heapFile: page %d not found in table %d", 
                    rid.pageId, tableId); }

    Page *p = old.getPage();
    if (p->readTableId() != tableId || p->readPageType() != P_HEAP) {
        return STATUS(Status::Code::NotFound, "heapFile: RID=(%d, %d) not in table %d", rid.pageId, rid.slotNum, tableId);
    }

    HeapPage oldHP(p);
    Status trySame = oldHP.updateRecord(rid.slotNum, rec, len);
    if (trySame.ok()) {
        outRID = rid;
        old.markDirty();
        return Status();
    }
    else if (trySame.is(Status::Code::InvalidSlot) || trySame.is(Status::Code::EmptySlot)) { 
        return ADD_FRAME(trySame, Status::Code::NotFound, "heapFile: Failed to update RID=(%d, %d)",
                        rid.pageId, rid.slotNum); 
    }
    else if (!trySame.is(Status::Code::NoSpace)) { 
        return ADD_FRAME(trySame, trySame.getCode(), "heapFile: Failed to update RID=(%d, %d)",
                        rid.pageId, rid.slotNum); 
    }
    old.release();

    // Page level update can't happen- insert somewhere new instead
    RID newRID;
    Status tryInsert = insertRecord(rec, len, newRID);
    if (!tryInsert.ok()) { return ADD_FRAME(tryInsert, tryInsert.getCode(), "heapFile: Failed to update RID=(%d, %d)",
                                            rid.pageId, rid.slotNum); }

    // We now have two record copies, so abort if the deletion fails
    PinnedPage del(&buffer, Key(rid.pageId));
    HeapPage delHP(del.getPage());
    CHECK(delHP.deleteRecord(rid.slotNum).ok(), "heapFile: Failed to delete original record=(%d, %d) on update",
            rid.pageId, rid.slotNum);
    del.markDirty();

    outRID = newRID;
    return Status();
}

/* Prints details about current heap file */
void HeapFile::dump() {
    printf("\nDUMPING HEAP FILE\n===================\n");
    printf("Start Page: %d\nTable Id: %d\n", startPage, tableId);

    pid itr = startPage;
    int32 numPages = 0;

    while (itr != INVALID_PAGE) {
        PinnedPage pp(&buffer, Key(itr));
        itr = pp.getPage()->readNextID();

        numPages++;
    }

    printf("Total pages: %d\n", numPages);
    printf("\n");
}

/* checkFile()
 *
 * pagesOut: passed set of page IDs walked over this heap file
 *
 * Internal function to validate integrity of a heap file. Does a few things:
 * - makes sure each page has correct prev/next pointers and in bounds
 * - each page is found only once
 * - chain is singly linked
 * 
 * For now returns a status, as down the line we may let
 * a user run checks like this.
 */
Status HeapFile::checkFile(std::set<pid> *pagesOut) {
    pid prev = INVALID_PAGE;
    pid itr = this->startPage;

    int numWalked = 0;

    while (itr != INVALID_PAGE) {
        // compiler can peel this for me LOLL
        PinnedPage pp(&buffer, Key(itr));
        Page *p = pp.getPage();

        // If we have already seen this page, there's a cycle
        if (pagesOut->count(itr) > 0) { return STATUS(Status::Code::Corrupt, "cycle found: page %d found twice", itr); }
        pagesOut->insert(itr);

        numWalked++;

        // Start of chain should point back to INVALID_PAGE
        if (itr == this->startPage && p->readPrevID() != INVALID_PAGE) {
            return STATUS(Status::Code::Corrupt, "First page=(%d) of heap=(%d) chain prev pointer isn't INVALID_PAGE",
                            itr, tableId);
        }

        // Current page should be a part of THIS heap
        if (p->readPageType() != P_HEAP || p->readTableId() != this->tableId) {
            return STATUS(Status::Code::Corrupt, "checkFile: Page id %d expected (page type=%d, tableid=%d) but got (page type=%d, tableid=%d)",
                            itr, P_HEAP, this->tableId, p->readPageType(), p->readTableId());
        }

        // Verify that a page and its predecessor point to each other
        if (p->readPrevID() != prev) {
            return STATUS(Status::Code::Corrupt, "checkFile: page %d: prev=%u, expected %u", itr, prev, p->readPrevID());
        }

        prev = itr;
        itr = p->readNextID();
    }

    return Status();
}