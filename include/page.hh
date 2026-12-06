#pragma once

#include <typedefs.hh>

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstddef>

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
    int32 tableId;
    int16 freePtr;
    int16 slotCount;
};
#pragma pack()

constexpr int16 HEADER_SIZE = sizeof(Header);

/* Special locations that are constant to EVERY page */
constexpr int16 LOC_PAGE_ID = offsetof(Header, pageid);
constexpr int16 LOC_PREV_PAGE = offsetof(Header, prevPage);
constexpr int16 LOC_NEXT_PAGE = offsetof(Header, nextPage);
constexpr int16 LOC_PAGE_TYPE = offsetof(Header, pageType);
constexpr int16 LOC_TABLE_ID = offsetof(Header, tableId);
constexpr int16 LOC_FREE_PTR = offsetof(Header, freePtr);
constexpr int16 LOC_SLOT_COUNT = offsetof(Header, slotCount);

static_assert(sizeof(Header) == 22, "Header size mismatch. Format changed on disk");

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
    void writeTableId(tid val);

    pid readPageID();
    pid readPrevID();
    pid readNextID();
    int16 readPageType();
    int16 readFreePtr();
    int16 readSlotCount();
    tid readTableId();
    
    void dump();
};

