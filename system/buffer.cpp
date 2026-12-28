#include <buffer.hh>

LL::LL() {
    head = new Frame(); /* SENTINEL head */
    tail = new Frame(); /* SENTINEL tail */

    head->prev = nullptr;
    head->next = tail;

    tail->prev = head;
    tail->next = nullptr;
}

LL::~LL() {
    /* Linked list only owns the HEAD and TAIL sentinels */
    delete head;
    delete tail;
}

void LL::insertHead(Frame *frame) {
    frame->prev = head;
    frame->next = head->next;

    head->next->prev = frame;
    head->next = frame;
}

void LL::moveToHead(Frame *frame) {
    // Already at head
    if (frame->prev == head) { return; }

    // unlink
    frame->prev->next = frame->next;
    frame->next->prev = frame->prev;

    frame->prev = head;
    frame->next = head->next;

    head->next->prev = frame;
    head->next = frame;
}

void LL::remove(Frame *frame) {
    frame->prev->next = frame->next;
    frame->next->prev = frame->prev;

    frame->prev = nullptr;
    frame->next = nullptr;
}

/* findVictim()
 *
 * Normally in an LRU cache we take from the tail, but, we have pin counts to deal
 * with and don't want to evict a node with a > 0 pin count. Instead, crawl up the list and
 * see if there is one we can take.
 */
Frame *LL::findVictim() {
    if (tail->prev == head) { return nullptr; }

    Frame *ret = tail->prev; // save reference

    // Crawl backwards until we find a frame without pins
    while ((ret != head) && (ret->pinCount > 0)) { 
        ret = ret->prev;
    }

    // We might end up at the head, bail
    if (ret == head) { return nullptr; }

    return ret;
}

void LL::dump() {
    Frame *iterate = head->next;
    
    printf("Dumping linked list: PID, page\n");
    while (iterate != tail) {
        iterate->print();
        
        iterate = iterate->next;
    }
    printf("=================\n\n");
}


/* Hashtable Functions */
HT::HT() {
    for (int i = 0; i < HT_SIZE; i++) {
        table[i] = nullptr;
    }
}

HT::~HT() {}

Frame *HT::find(Key key) {
    int32 index = key.getHash();

    Frame *iterate = table[index];
    while (iterate) {
        if (iterate->key.equals(key)) { return iterate; }

        iterate = iterate->bucketNext;
    }

    return nullptr;
}

void HT::insert(Frame *frame) {
    int32 index = frame->key.getHash();

    // Set it to the new front of the list
    frame->bucketNext = table[index];
    table[index] = frame;
}

void HT::remove(Key key) {
    int32 index = key.getHash();

    // Need to consider case of unlinking head
    Frame *prev = nullptr;
    Frame *iterate = table[index];
    while (iterate) {
        // Unlink if found
        if (iterate->key.equals(key)) {
            // If we have a previous we are NOT at head
            // Otherwise, set table index start to next ptr
            if (prev) { prev->bucketNext = iterate->bucketNext; }
            else { table[index] = iterate->bucketNext; }

            return;
        }

        prev = iterate;
        iterate = iterate->bucketNext;
    }
}

void HT::dump() {
    printf("DUMPING HASH TABLE:\n");
    for (int i = 0; i < HT_SIZE; i++) {
        Frame *iterate = table[i];

        if (iterate) {
            printf("Bucket %d:\n", i);

            while (iterate) {
                iterate->print();
                
                iterate = iterate->bucketNext;
            }
        }
    }
    printf("=================\n\n");
}

/* Cache Functions */
LRUCache::LRUCache(int32 capacity) {
    this->capacity = capacity;
    this->size = 0;
}

LRUCache::~LRUCache() {}

Frame *LRUCache::get(Key key) {
    Frame *found = this->ht.find(key);

    if (!found) { return nullptr; } // Cache miss

    this->ll.moveToHead(found);
    return found; // hit
}

/* victim()
 *
 * Returns an unpinned frame that could be evicted, or nullptr if every frame
 * is pinned without changing the cache
 */
Frame *LRUCache::victim() {
    return this->ll.findVictim();
}

/* insert()
 * frame: frame to add, must not already be in the cache
 *
 * Assumes there is room. Keeps the list and hashtable in step.
 */
void LRUCache::insert(Frame *frame) {
    this->ll.insertHead(frame);
    this->ht.insert(frame);
    this->size++;
}

/* remove()
 * frame: frame currently in the cache
 *
 * Unlinks the frame from both the list and hashtable. Does not free it.
 */
void LRUCache::remove(Frame *frame) {
    this->ll.remove(frame);
    this->ht.remove(frame->key);
    this->size--;
}

/* set()
 * frame: the frame intended to be added to the cache
 * evict: if a frame is evicted when set, this var is set to that frame
 *
 * If the given frame is already in the cache, it will be moved to the front of the
 * list. If it isn't, a node will be (or attempted to be) evicted from the linked
 * list and placed in the 'evict' param.
 */
bool LRUCache::set(Frame *frame, Frame **evict) {
    /* If in the cache already, move to the front */
    Frame *found = this->ht.find(frame->key);
    if (found) {
        this->ll.moveToHead(found);
        *evict = nullptr;
        return true;
    }

    /* If the cache is full, determine if we can evict something */
    *evict = nullptr;
    if (this->size >= this->capacity) {
        Frame *candidate = this->victim();

        if (!candidate) {
            return false; // All are pinned
        }

        /* Something will be evicted, set it in the param */
        this->remove(candidate);
        *evict = candidate;
    }

    /* Safe to insert */
    this->insert(frame);

    return true;
}

void LRUCache::dump() {
    printf("DUMPING LRUCache\n=============\n");
    this->ll.dump();
    this->ht.dump();
}

/* BUFFER Functions */
Buffer::Buffer(int32 capacity, Disk &disk) : cache(capacity), disk(disk) {}

/* Will not write dirty pages to disk, will forcefully clear the memory */
Buffer::~Buffer() {
    // Iterate and actually free memory and delete the frames
    Frame *itr = this->cache.ll.head->next;
    while (itr != nullptr && itr != this->cache.ll.tail) {
        Frame *next = itr->next;
        delete itr;
        itr = next;
    }
}

/* makeRoom()  
 *
 * Evicts and frees a frame with zero pins, if possible.
 */
Status Buffer::makeRoom() {
    if (this->cache.size < this->cache.capacity) { return Status(); }

    // Find a potential eviction
    Frame *victim = this->cache.victim();
    if (!victim) { return STATUS(Status::Code::BufferFull, "All frames pinned!"); }

    /* If the write fails the victim stays cached, so its changes aren't lost */
    if (victim->dirty) {
        Status write = this->disk.writePage(victim->key.pageid, victim->page->getData());
        if (!write.ok()) { 
            return ADD_FRAME(write, write.getCode(), "Failed to write dirty victim frame with id %d to disk", victim->key.pageid); 
        }
        victim->dirty = false;
    }

    this->cache.remove(victim);
    
    delete victim;
    return Status();
}

/* newPage()
 * 
 * pageId: page number returned by allocator
 * outPage: pointer to the allocated page
 */
Status Buffer::newPageAndPin(pid &pageId, Page **outPage) {
    // Before we do anything life threatening, make sure a frame can
    // actually be evicted from the cache because we need to insert the new page
    Status evict = makeRoom();
    if (!evict.ok()) { return ADD_FRAME(evict, evict.getCode(), "Failed to free a frame in the buffer"); }

    /* At this point a frame is free, but this is fine if anything fails */

    pid newId;
    Status s = this->disk.allocatePage(&newId);
    if (!s.ok()) { return ADD_FRAME(s, s.getCode(), "Failed to allocated new page"); }

    pageId = newId;

    /* Since it is new and zero'ed out, we don't need a page read */
    Frame *f = new Frame(Key(newId));
    f->pinCount = 1;
    f->dirty = false;
    this->cache.insert(f);

    *outPage = f->page;
    return Status();
}

/* pinPage()
 * key: key struct uniquely identifying a page
 * outPage: Pointer to a page pointer, which is set to the desired
 *          page.
 *
 * Will either increment the pin count of a page in the buffer, or
 * pull the page from disk and set it in 'outPage.'
 */
Status Buffer::pinPage(Key key, Page **outPage) {
    // Validate requested page
    Status check = this->checkPageId(key.pageid);
    if (!check.ok()) { return ADD_FRAME(check, check.getCode(), "Invalid Page id %d", key.pageid); }
    
    // Check cache. If in cache, simply increment pin count
    Frame *search = this->cache.get(key);
    if (search) {
        search->pinCount++;
        *outPage = search->page;
        return Status();
    }

    // FACTOR OUT
    // Removal should be the last thing we do, so we don't leak in the cache
    Status s = makeRoom();
    if (!s.ok()) { return ADD_FRAME(s, s.getCode(), "Failed to free a frame in the buffer"); }

    /* It must be in the disk. Fetch from disk */
    Frame *newFrame = new Frame(key);
    Status readStatus = this->disk.readPage(key.pageid, newFrame->page->getData());
    if (!readStatus.ok()) { // Rare, but a disk read can fail so we don't need the frame
        delete newFrame;
        return STATUS(Status::Code::IOError, "Failed to pin page %d", key.pageid);
    }

    /* Only a fully loaded frame goes in the cache, already pinned for the caller */
    newFrame->pinCount++;
    this->cache.insert(newFrame);

    *outPage = newFrame->page;
    return Status();
}

void Buffer::markDirty(Key key) {
    // We only mark cache frames dirty, there's nothing in disk. Just
    // exit if we don't find anything
    Frame *search = this->cache.get(key);
    if (!search) { return; }

    search->dirty = true;
}

/* unpinPage()
 * key: unique identifier for a page in the buffer
 *
 * Will decrement the pin count of a page in the buffer. No disk opertions.
 */
Status Buffer::unpinPage(Key key) {
    Frame *search = this->cache.get(key);
    if (!search) { 
        return STATUS(Status::Code::NotFound, "Failed to unpin page %d", key.pageid); 
    }

    /* maybe this will save me a horrible debug later */
    if (search->pinCount <= 0) {
        return STATUS(Status::Code::NegativePins, "Negative pins, somehow");
    }

    search->pinCount--;

    return Status();
}

/* flush()
 *
 * Will iterate over the frames in the buffer, writing each to disk
 * with a dirty bit.
 */
Status Buffer::flush() {
    Frame *iterate = this->cache.ll.head->next;

    while (iterate != this->cache.ll.tail) {
        /* Try a page write if dirty, otherwise bail */
        if (iterate->dirty) {
            Status write = this->disk.writePage(iterate->key.pageid, iterate->page->getData());

            if (!write.ok()) { 
                return ADD_FRAME(write, Status::Code::IOError, "Failed to flush dirty page %d", iterate->key.pageid); 
            }

            iterate->dirty = false;
        }

        iterate = iterate->next;
    }

    return Status();
}


Status Buffer::checkPageId(pid pageid) {
    Status s = disk.checkPageId(pageid);
    if (s.ok()) { return Status(); }
    if (s.is(Status::Code::InvalidPage)) { return ADD_FRAME(s, s.getCode(), "Page ID %d invalid", pageid); }
    return STATUS(Status::Code::IOError, "Failed to validate page ID %d", pageid);
}

void Buffer::dump() {
    printf("DUMPING BUFFER:\n===================\n");
    printf("Cache Size: %d\n\n", this->cache.size);
    this->cache.dump();
}

/* Internal: Returns pin count of a page by Key */
int32 Buffer::getPinCount(Key key) {
    Frame *f = cache.ht.find(key);
    return f ? f->pinCount : 0;
}

/* Internal: returns total pins across buffer for testing invariants */
int32 Buffer::getTotalPins() {
    Frame *itr = this->cache.ll.head->next;
    int32 count = 0;

    while (itr != this->cache.ll.tail) {
        count += itr->pinCount;
        itr = itr->next;
    }

    return count;
}