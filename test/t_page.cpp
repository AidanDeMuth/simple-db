#include <simpledb.hh>

void testBounds() {
    Page p;
    EXPECT_ABORT(p.checkBounds(-1, 0));
    EXPECT_ABORT(p.checkBounds(PAGE_SIZE, 0));

    // It doesn't throw, so just write a bunch
    p.checkBounds(PAGE_SIZE - 1, 1);
    EXPECT_ABORT(p.checkBounds(PAGE_SIZE - 2, 3));
}

void testReadWrite() {
    Page p;

    // Test each write
    p.writeByte(0, 'A');
    p.writeInt16(10, -300);
    p.writeInt32(20, -70000);

    // Test each read
    assert(p.readByte(0) == 'A');
    assert(p.readInt16(10) == -300);
    assert(p.readInt32(20) == -70000);

    // Test read/write buffer
    byte rwSample[] = "test som3 bytes";
    byte rwTest[sizeof(rwSample)] = {0};

    p.writeBytes(rwSample, 100, sizeof(rwSample));
    p.readBytes(rwTest, 100, sizeof(rwSample));

    assert(memcmp(rwSample, rwTest, sizeof(rwSample)) == 0);

    // Test moveBytes
    byte moveSample[] = "test som3 bytes";
    p.writeBytes(moveSample, 500, sizeof(moveSample));
    p.moveBytes(50, 500, sizeof(moveSample));
    byte moveTest[sizeof(moveSample)] = {0};
    p.readBytes(moveTest, 50, sizeof(moveSample));

    assert(strlen((const char *) moveTest) == strlen((const char *) moveSample));
    assert(!memcmp(moveSample, moveTest, sizeof(moveSample)));
}

void testHeader() {
    Page p;

    p.writePageID(1);
    p.writeNextID(2);
    p.writePageType(P_HEADER);
    p.writePrevID(3);
    p.writeSlotCount(10);
    p.writeTableId(500);
    p.writeFreePtr(1024);

    assert(p.readPageID() == 1);
    assert(p.readNextID() == 2);
    assert(p.readPageType() == P_HEADER);
    assert(p.readPrevID() == 3);
    assert(p.readSlotCount() == 10);
    assert(p.readTableId() == 500);
    assert(p.readFreePtr() == 1024);
}

int main() {
    testBounds();
    testReadWrite();
    testHeader();
}