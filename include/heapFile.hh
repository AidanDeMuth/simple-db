#pragma once

#include <typedefs.hh>

#include <buffer.hh>
#include <heapPage.hh>

#include <check.hh>
#include <status.hh>
#include <set>

/* Record ID - Unique identifier for every record */
struct RID {
    pid pageId;
    int16 slotNum;

    // Needed for set comparison (mostly testing)
    bool operator<(const RID &other) const {
        if (pageId != other.pageId) { return pageId < other.pageId; }
        return slotNum < other.slotNum;
    }

    bool operator==(const RID &other) const {
        return pageId == other.pageId && slotNum == other.slotNum;
    }
};

constexpr int16 RID_SIZE = sizeof(struct RID);

/* HeapFile
 *
 * An unordered set of pages belonging to a table. 
 * One heapfile = one table. Heaps are constructed by linking pages as a
 * linked-list by their in memory page pointers.
 */
class HeapFile {
private:
    pid startPage;
    tid tableId;
    Buffer &buffer;

public:
    HeapFile(pid startPage, tid tableId, Buffer &buffer);
    ~HeapFile();

    static Status createHeap(Buffer &buffer, tid tableId, pid &outPage);
 
    /* Record I/O */
    Status readRecord(RID rid, byte *buf, int16 bufLen, int16 &recLen);
    Status allocAndLink(PinnedPage &curr, const byte *rec, int16 len, RID &rid);
    Status insertRecord(const byte *rec, int16 len, RID &rid);
    Status deleteRecord(RID rid);
    Status updateRecord(RID rid, const byte *rec, int16 len, RID &outRID);

    void dump();
    Status checkFile(std::set<pid> *pagesOut);
};