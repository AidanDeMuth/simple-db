#pragma once

#include <typedefs.hh>

#include <cstdio>
#include <cstring>
#include <cstdlib>

/* Globally defined page size in bytes */
constexpr int16 PAGE_SIZE = 4096;
constexpr int32 INVALID_PAGE = -1;

/* Container for all information found in a struct
 *
 * We don't really care about this, having the size is just nice.
 */

#pragma pack(1)
struct Header {
    int32 pageid;
    int32 prevPage;
    int32 nextPage;
    int16 pageType;
    int16 freePtr;
    int16 slotCount;
};
#pragma pack()

constexpr int32 HEADER_SIZE = sizeof(Header);

/* Special locations that are constant to EVERY page */
constexpr int32 LOC_PAGE_ID = 0;
constexpr int32 LOC_PREV_PAGE = 4;
constexpr int32 LOC_NEXT_PAGE = 8;
constexpr int16 LOC_PAGE_TYPE = 12;
constexpr int16 LOC_FREE_PTR = 14;
constexpr int16 LOC_FREE_SPACE = 16;

/* Page Types */
constexpr int16 P_NULL = -1;
constexpr int16 P_HEADER = 1;
constexpr int16 P_SPACEMAP = 2;
constexpr int16 P_HEAP = 3;

/* Everything big endian */
class Page {
public:
    byte data[PAGE_SIZE];

    Page();
    ~Page();

    /* Access the buffer */
    byte *getData();

    /* Error handling */
    void checkBounds(int16 loc, int16 len);

    /* Header Metadata, not super useful, just cleaner than raw accesses in the buffer */
    Header readHeader();
    void writeHeader(Header h);

    /* PAGE I/O */
    void writeByte(int16 loc, byte val);
    void writeInt16(int16 loc, int16 val);
    void writeInt32(int16 loc, int32 val);
    byte readByte(int16 loc);
    int16 readInt16(int16 loc);
    int32 readInt32(int16 loc);
    void writeBytes(const byte *buf, int16 offset, int16 len);
    void readBytes(byte *buf, int16 offset, int16 len);
    void moveBytes(int16 destLoc, int16 startLoc, int16 len);

    /* Table Metadata */
    void writePageID(pid val);
    void writePrevID(pid val);
    void writeNextID(pid val);
    void writePageType(int16 val);
    void writeFreePtr(int16 val);
    void writeSlotCount(int16 val);

    pid readPageID();
    pid readPrevID();
    pid readNextID();
    int16 readPageType();
    int16 readFreePtr();
    int16 readSlotCount();
    
    void dump();
};

