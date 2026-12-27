#include <heapFile.hh>
#include <assert.h>
#include <testHelper.hh>

std::string filePath = "test/test_db_files/test_heap_file.txt";

void testCreateHeap() {
    Disk d(filePath);
    d.deleteDB();

    d.createDB();
    d.openDB();
    Buffer b(1, d);

    tid tableId = 1;
    
    pid outPage;
    assert(HeapFile::createHeap(b, tableId, outPage).ok());
    
    /* Verify it is in cache and unpinned */
    assert(b.cache.size == 1);
    assert(b.getPinCount(Key(outPage)) == 0);

    /* Make sure page got stamped */
    PinnedPage pp(&b, Key(outPage));
    Status read = pp.getStatus();
    assert(read.ok());
    assert(pp.getPage()->readTableId() == tableId);
    assert(pp.getPage()->readPageID() == outPage);

    /* Make sure one more pin errs */
    assert(HeapFile::createHeap(b, tableId + 1, outPage).is(Status::Code::BufferFull));

    d.closeDB();
    d.deleteDB();
}

void testReadRecord() {
    Disk d(filePath);
    d.deleteDB();

    d.createDB();
    d.openDB();
    Buffer b(3, d);

    // init
    pid initPage;
    tid tableId = 1;
    HeapFile::createHeap(b, tableId, initPage);
    HeapFile hf(initPage, tableId, b);

    // Static error checks
    int16 errLen;
    EXPECT_ABORT(hf.readRecord({0, 1}, nullptr, 10, errLen));

    // Pin 3 pages in a buffer that holds 2. Test buffer full error,
    // and reading invalid records
    pid id1;
    pid id2;

    PinnedPage pp1 = PinnedPage::newPage(&b, id1);
    HeapPage hp(pp1.getPage());
    hp.init(id1, tableId);

    PinnedPage pp2 = PinnedPage::newPage(&b, id2);
    hp = HeapPage(pp2.getPage());
    hp.init(id2, tableId);

    // Invalid Slot and Invalid Page
    byte buf[256];
    int16 len;

    assert(hf.readRecord({id1, 5}, buf, 256, len).is(Status::Code::NotFound));
    assert(hf.readRecord({-1, 5}, buf, 256, len).is(Status::Code::NotFound));

    // Page Doesn't belong to table
    pid id3;
    PinnedPage pp3 = PinnedPage::newPage(&b, id3);
    assert(hf.readRecord({id3, 5}, buf, 256, len).is(Status::Code::NotFound));

    // Buffer full
    pid err;
    PinnedPage pp4 = PinnedPage::newPage(&b, err);
    assert(pp4.getStatus().is(Status::Code::BufferFull));

    // A successful case
    pp3.release();
    PinnedPage pp5 = PinnedPage::newPage(&b, id3);
    HeapPage hpGood(pp5.getPage());
    hpGood.init(id3, tableId);

    int16 slot;
    hpGood.insertRecord((const byte *) "1234567890", 10, slot);

    byte bufGood[256];
    int16 recLenGood;
    assert(hf.readRecord({id3, slot}, bufGood, 256, recLenGood).ok());
    assert(!memcmp(bufGood, "1234567890", 10));
    assert(recLenGood == 10);

    d.closeDB();
    d.deleteDB();
}

void testInsertRecord() { 
    Disk d(filePath);
    d.deleteDB();

    d.createDB();
    d.openDB();

    // STATIC ERROR CHECKS
    pid errPage = -1;
    tid errTable = -1;
    Buffer errBuffer(3, d);
    HeapFile errhf(errPage, errTable, errBuffer);
    RID errRID;
    EXPECT_ABORT(errhf.insertRecord(nullptr, 3, errRID));
    EXPECT_ABORT(errhf.insertRecord((const byte *) "abc", -1, errRID));
    EXPECT_ABORT(errhf.insertRecord((const byte *) "", 0, errRID));

    // Setup
    pid pageId;
    tid tableId = 1;
    Buffer b(3, d);
    HeapFile::createHeap(b, tableId, pageId);
    HeapFile hf(pageId, tableId, b);

    // TooLarge
    byte tooBig[HeapPage::maxRecordSize() + 1] = {0};
    RID bigRID;
    assert(hf.insertRecord(tooBig, HeapPage::maxRecordSize() + 1, bigRID).is(Status::Code::TooLarge));

    // First page insert (Size of max record)
    byte fits[HeapPage::maxRecordSize()] = {0};
    RID fitRID;
    assert(hf.insertRecord(fits, HeapPage::maxRecordSize(), fitRID).ok());

    PinnedPage fitCheck(&b, Key(fitRID.pageId));
    Page *fitPage = fitCheck.getPage();
    assert(fitPage->readNextID() == INVALID_PAGE && fitPage->readPrevID() == INVALID_PAGE);
    assert(fitPage->readSlotCount() == 1);
    assert(fitRID.slotNum == 0 && fitRID.pageId == fitPage->readPageID());

    // Force an insert of a new page, then validate the links
    RID smallRID;
    const byte *small = (const byte *) "abcdefgh";
    assert(hf.insertRecord(small, 8, smallRID).ok());

    PinnedPage smallCheck(&b, Key(smallRID.pageId));
    Page *smallPage = smallCheck.getPage();
    assert(smallPage->readNextID() == INVALID_PAGE && smallPage->readPrevID() == fitRID.pageId);
    assert(fitPage->readNextID() == smallRID.pageId && fitPage->readPrevID() == INVALID_PAGE);
    assert(smallPage->readSlotCount() == 1);
    assert(smallRID.slotNum == 0 && smallRID.pageId == smallPage->readPageID());

    d.closeDB();
    d.deleteDB();
}

void testDeleteRecord() {
    Disk d(filePath);
    d.deleteDB();

    d.createDB();
    d.openDB();

    // STATIC ERROR CHECKS
    pid pageId;
    tid tableId = 1;
    Buffer buffer(3, d);
    HeapFile::createHeap(buffer, tableId, pageId);
    HeapFile hf(pageId, tableId, buffer);
    assert(hf.deleteRecord({-1, 0}).is(Status::Code::NotFound));

    // Invalid table ID / page type
    PinnedPage forced(&buffer, Key(pageId));
    forced.getPage()->writePageType(INVALID_PAGE);
    assert(!hf.deleteRecord({pageId, 0}).ok());
    forced.getPage()->writePageType(P_HEAP);

    forced.getPage()->writeTableId(-1);
    assert(!hf.deleteRecord({pageId, 0}).ok());
    forced.getPage()->writeTableId(tableId);
    forced.release();

    // Add a real record, then check wrong slots
    RID add;
    hf.insertRecord((const byte *) "abcdefgh", 8, add);
    assert(hf.deleteRecord({pageId, 5}).is(Status::Code::NotFound));

    // Check that deletion with the same RID works
    assert(hf.deleteRecord(add).ok());

    // Should be a dead slot now, verify it fails
    assert(hf.deleteRecord(add).is(Status::Code::NotFound));

    d.closeDB();
    d.deleteDB();
}

void testUpdateRecord() {
    Disk d(filePath);
    d.deleteDB();

    d.createDB();
    d.openDB();

    // STATIC ERROR CHECKS
    pid pageId;
    tid tableId = 1;
    Buffer buffer(3, d);
    HeapFile::createHeap(buffer, tableId, pageId);
    HeapFile hf(pageId, tableId, buffer);
    RID errRID;
    EXPECT_ABORT(hf.updateRecord({1, 1}, nullptr, 5, errRID));
    EXPECT_ABORT(hf.updateRecord({1, 1}, (const byte *) "", -1, errRID));

    // TooLarge
    assert(hf.updateRecord({1, 1}, (const byte *) "", HeapPage::maxRecordSize() + 1, errRID)
            .is(Status::Code::TooLarge));

    // Same page update success
    RID first;
    hf.insertRecord((const byte *) "12345678", 8, first);
    RID firstMatch;
    hf.updateRecord(first, (const byte *) "abcdefgh", 8, firstMatch);
    assert(first.pageId == firstMatch.pageId && 
            first.slotNum == firstMatch.slotNum);

    // Insert another after, force same page update. First record
    // will move after second and keep RID
    RID second;
    hf.insertRecord((const byte *) "AAAA", 4, second);

    RID moveFirst;
    assert(hf.updateRecord(first, (const byte *) "BBBBBCCCCC", 10, moveFirst).ok());
    assert(moveFirst.pageId == first.pageId &&
            moveFirst.slotNum == moveFirst.slotNum);

    // Update small record to fit a full page, forcing a new page
    RID moveSecond;
    assert(hf.updateRecord(second, (const byte *) "", HeapPage::maxRecordSize(), moveSecond).ok());
    assert(moveSecond.pageId != moveFirst.pageId);
    assert(moveSecond.slotNum == 0);

    PinnedPage checkFirstPage(&buffer, Key(moveFirst.pageId));
    Page *p1 = checkFirstPage.getPage();
    PinnedPage checkSecondPage(&buffer, Key(moveSecond.pageId));
    Page *p2 = checkSecondPage.getPage();

    assert(p1->readNextID() == p2->readPageID());
    assert(p2->readPrevID() == p1->readPageID());
    HeapPage hp1(p1);
    HeapPage hp2(p2);

    hf.dump();

    // Check the second is full, and record was deleted on first
    assert(hp1.getFreeSpace() == PAGE_SIZE - HEADER_SIZE - SLOT_SIZE - 10);
    assert(hp1.isDeadSlot(1));
    assert(hp2.getFreeSpace() == 0);

    d.closeDB();
    d.deleteDB();
}

int main() {
    testCreateHeap();
    testReadRecord();
    testInsertRecord();
    testDeleteRecord();
    testUpdateRecord();
}
