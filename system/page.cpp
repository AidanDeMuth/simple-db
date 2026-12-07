#include <page.hh>

Page::Page() : data{} {  }

Page::~Page() {  }

Header Page::readHeader() {
    Header h;
    h.pageid = readPageID();
    h.prevPage = readPrevID();
    h.nextPage = readNextID();
    h.pageType = readPageType();
    h.tableId = readTableId();
    h.freePtr = readFreePtr();
    h.slotCount = readSlotCount();
    return h;
}

void Page::writeHeader(Header h) {
    writePageID(h.pageid);
    writePrevID(h.prevPage);
    writeNextID(h.nextPage);
    writePageType(h.pageType);
    writeTableId(h.tableId);
    writeFreePtr(h.freePtr);
    writeSlotCount(h.slotCount);
}

byte *Page::getData() {
    return this->data;
}

void Page::checkBounds(int16 loc, int16 len) {
    // 16 bit ints promote, this is safe
    if ((loc < 0) || (len <= 0) || ((loc + len) > PAGE_SIZE)) {
        fprintf(stderr, "Tried to read/write %d bytes at offset %d\n", len, loc);
        abort();
    }
}

void Page::writeByte(int16 loc, byte val) {
    checkBounds(loc, sizeof(byte));
    data[loc] = val;
}

void Page::writeInt16(int16 loc, int16 val) {
    checkBounds(loc, sizeof(int16));
    data[loc] = (val >> 8) & 0xFF;
    data[loc + 1] = val & 0xFF;
}

void Page::writeInt32(int16 loc, int32 val) {
    checkBounds(loc, sizeof(int32));
    data[loc] = (val >> 24) & 0xFF;
    data[loc + 1] = (val >> 16) & 0xFF;
    data[loc + 2] = (val >> 8) & 0xFF;
    data[loc + 3] = val & 0xFF;
}

byte Page::readByte(int16 loc) {
    checkBounds(loc, sizeof(byte));
    return data[loc];
}

int16 Page::readInt16(int16 loc) {
    checkBounds(loc, sizeof(int16));
    return (data[loc] << 8) | 
            (data[loc + 1]);
}

int32 Page::readInt32(int16 loc) {
    checkBounds(loc, sizeof(int32));
    return (int32)(((uint32) data[loc]     << 24) |
                   ((uint32) data[loc + 1] << 16) |
                   ((uint32) data[loc + 2] << 8)  |
                    (uint32) data[loc + 3]);
}

/* Write @buf into page at offset @offset with length @len */
void Page::writeBytes(const byte *buf, int16 offset, int16 len) {
    checkBounds(offset, len);
    memcpy((data + offset), buf, len);
}

/* Read @len bytes from page offset @offset into buffer @buf */
void Page::readBytes(byte *buf, int16 offset, int16 len) {
    checkBounds(offset, len);
    memcpy(buf, (data + offset), len);
}

/* Moves @len bytes from @startLoc to @destLoc */
void Page::moveBytes(int16 destLoc, int16 startLoc, int16 len) {
    checkBounds(startLoc, len);
    checkBounds(destLoc, len);
    memmove(data + destLoc, data + startLoc, len);
}

/* TABLE METADATA WRITES */
void Page::writePageID(pid val) { writeInt32(LOC_PAGE_ID, val); }
void Page::writePrevID(pid val) { writeInt32(LOC_PREV_PAGE, val); }
void Page::writeNextID(pid val) { writeInt32(LOC_NEXT_PAGE, val); }
void Page::writePageType(int16 val) { writeInt16(LOC_PAGE_TYPE, val); }
void Page::writeTableId(tid val) { writeInt32(LOC_TABLE_ID, val); }
void Page::writeFreePtr(int16 val) { writeInt16(LOC_FREE_PTR, val); }
void Page::writeSlotCount(int16 val) { writeInt16(LOC_SLOT_COUNT, val); }

/* TABLE METADATA READS */
pid Page::readPageID() { return readInt32(LOC_PAGE_ID); };
pid Page::readPrevID() { return readInt32(LOC_PREV_PAGE); };
pid Page::readNextID() { return readInt32(LOC_NEXT_PAGE); };
int16 Page::readPageType() { return readInt16(LOC_PAGE_TYPE); };
tid Page::readTableId() { return readInt32(LOC_TABLE_ID); };
int16 Page::readFreePtr() { return readInt16(LOC_FREE_PTR); };
int16 Page::readSlotCount() { return readInt16(LOC_SLOT_COUNT); };

/* Dump a 32 byte wide map of the page for debugging */
void Page::dump() {
    printf("\nDUMPING PAGE BYTES\n------------------\n");
    for (int i = 0; i < PAGE_SIZE; i++) {
        if (i % 32 == 0) { printf("\n"); } // Create a new line every 32 bytes
        // printf("%02X ", page->data[i]);
        printf("%d ", (int32) data[i]);
    }
    printf("\n");
}
