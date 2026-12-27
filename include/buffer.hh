#pragma once

#include <typedefs.hh>

#include <page.hh>
#include <disk.hh>

#include <check.hh>

constexpr int32 HT_SIZE = 100;
constexpr int32 HT_MODULO = 100;

/* Key
 *
 * The key struct is a grouping of unique identifiers for a frame. Provides functionality
 * for hashing and comparing.
 */
struct Key {
    pid pageid;

    Key(pid pageid = -1) : pageid(pageid) {}

    bool equals(Key other) {
        return pageid == other.pageid;
    }

    int32 getHash() {
        return pageid % HT_MODULO;
    }
    
    void print() {
        printf("pageid: %d\n", pageid);
    }
};

/* Frame
 *
 * The grouping of a heap page and its metadata to be stored in the buffer. Uniquely
 * identified by the key.
 */
struct Frame {
    Key key;
    Page *page;

    bool dirty;     /* Dirty bit, described whether a page has been written to or not in the cache */
    int32 pinCount; /* The number of active transactions using the page- essentially > 0 means DO NOT EVICT ME */

    /* PREV and NEXT pointers for the LINKED LIST */
    Frame *prev;
    Frame *next;

    /* BUCKET CHAIN pointers for the HASHTABLE */
    Frame *bucketNext;

    Frame() :
        key(Key(-1)),
        page(new Page()),
        dirty(0),
        pinCount(0),
        prev(nullptr),
        next(nullptr),
        bucketNext(nullptr) {}
    Frame(Key k) :
        key(k),
        page(new Page()),
        dirty(0),
        pinCount(0),
        prev(nullptr),
        next(nullptr),
        bucketNext(nullptr) {}

    // Heap page no longer needed
    ~Frame() {
        delete page;
    }

    void print() {
        printf("Key: "); key.print();
        printf("HP ptr: %p\t dirty: %d\t pin count: %d\n", page, dirty, pinCount);
    }
};

/* LL()
 *
 * Linked List class for the LRU Cache
 */
class LL {
public:
    Frame *head;
    Frame *tail;

    LL();
    ~LL();

    void insertHead(Frame *frame);
    void moveToHead(Frame *frame);
    void remove(Frame *frame);
    Frame *findVictim();

    void dump();
};

/* HT()
 *
 * Hashtable class for the LRU Cache
 */
class HT {
public:
    Frame *table[HT_SIZE];

    HT();
    ~HT();


    Frame *find(Key key);
    void insert(Frame *frame);
    void remove(Key key);
    

    void dump();
};

/* class LRUCache()
 *
 * Implementation of an LRU cache, wrapping classes LL and HT
 */
class LRUCache {
public:
    LL ll;
    HT ht;

    int32 size;
    int32 capacity;

    LRUCache(int32 capacity);
    ~LRUCache();

    Frame *get(Key key);
    Frame *victim();
    void insert(Frame *frame);
    void remove(Frame *frame);
    bool set(Frame *frame, Frame **evict);

    void dump();
};

/* class Buffer()
 *
 * Wraps LRU cache and provides the API of the buffer manager. This class
 * MANAGES MEMORY, as it is responsible for the allocation and deletion of 
 * Frames
 */
class Buffer {
public:
    LRUCache cache;
    Disk &disk;

    Buffer(int32 capacity, Disk &disk);
    ~Buffer();

    Status newPageAndPin(pid &pageId, Page **outPage);
    Status makeRoom();
    Status pinPage(Key key, Page **outPage);
    void markDirty(Key key);
    Status unpinPage(Key key);
    Status flush();
    
    Status checkPageId(pid pageid);

    void dump();
    int32 getPinCount(Key key); // for testing
    int32 getTotalPins();
};


/* PinnedPage() 
 *
 * Pages are often pinned and unpinned within the same scope. This ties
 * the lifecycle of a pin to a friendlier object.
 */
class PinnedPage {
private:
    Buffer *buffer = nullptr;
    Key key;

    Page *page = nullptr;
    Status status;
public:
    PinnedPage() = default;
    PinnedPage(Buffer *buffer, Key key): buffer(buffer), key(key) {
        CHECK(buffer != nullptr, "PinnedPage received a null pointer");

        this->status = buffer->pinPage(key, &page);
        if (!this->status.ok()) {
            this->buffer = nullptr;
            this->page = nullptr;
        }
    }
    static PinnedPage newPage(Buffer *buffer, pid &pid) {
        CHECK(buffer != nullptr, "PinnedPage received a null pointer");

        PinnedPage pp;
        pp.status = buffer->newPageAndPin(pid, &pp.page);

        if (pp.status.ok()) {
            pp.buffer = buffer;
            pp.key = Key(pid);
        }
        else {
            pp.page = nullptr;
        }

        return pp;
    }
    void release() {
        if (this->buffer == nullptr) { return; }

        Status s = buffer->unpinPage(key);
        CHECK(s.ok(), "PinnedPage: failed to unpin page");

        buffer = nullptr;
        page = nullptr;
    }
    ~PinnedPage() {
        release();
    }

    void markDirty() { buffer->markDirty(key); }
    Status getStatus() { return status; }
    Page *getPage() { return page; }
};