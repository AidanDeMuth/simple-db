#include <simpledb.hh>

std::string path = "test/test_db_files/test_buffer_rw";
std::string freePath = "test/test_db_files/test_buffer_frees";
std::string evictPath = "test/test_db_files/test_buffer_evict";

void testLRUCacheSimple() {
    LRUCache cache = LRUCache(3);
    assert(cache.capacity == 3);
    
    Frame *evict = nullptr;
    for (int i = 0; i < 3; i++) {
        assert(cache.set(new Frame(Key(i)), &evict));
        assert(evict == nullptr);
    }

    assert(cache.size == 3);

    for (int i = 0; i < 3; i++) {
        Frame *check = cache.get(Key(i));
        assert(check->key.pageid == i);
    }

    /* The cache doesn't own frames, so clean up here */
    for (int i = 0; i < 3; i++) {
        Frame *f = cache.get(Key(i));
        cache.remove(f);
        delete f;
    }
    assert(cache.size == 0);
}

void testLRUCacheReplacement() {
    LRUCache cache = LRUCache(100);

    Frame *evict = nullptr;
    for (int i = 0; i < 100; i++) {
        cache.set(new Frame(Key(i)), &evict);
    }
    for (int i = 100; i < 200; i++) {
        cache.set(new Frame(Key(i)), &evict);
        assert(evict->key.pageid == (i - 100));
        delete evict; /* set() hands the evicted frame back to us */
    }

    // Ensure old ones got replaced
    assert(cache.size == 100);
    for (int i = 0; i < 100; i++) {
        assert(cache.get(Key(i)) == nullptr);
    }
    for (int i = 100; i < 200; i++) {
        Frame *check = cache.get(Key(i));

        assert(check->key.pageid == i);
    }

    for (int i = 100; i < 200; i++) {
        Frame *f = cache.get(Key(i));
        cache.remove(f);
        delete f;
    }
}

void testPins() {
    remove(path.c_str()); /* Clear leftovers from a crashed run */
    Disk *disk = new Disk(path);
    assert(disk->createDB().ok());
    assert(disk->openDB().ok());

    /* createDB() makes page 0, allocate 1-3 */
    int32 id;
    for (int i = 1; i < 4; i++) {
        assert(disk->allocatePage(&id).ok());
        assert(id == i);
    }

    Page *page = new Page();
    page->writeByte(5, 'A');

    for (int i = 0; i < 4; i++) {
        assert(disk->writePage(i, page->getData()).ok());
    }

    Buffer buffer = Buffer(3, *disk);
    Page *myPage;
    assert(buffer.pinPage(0, &myPage).ok());
    assert(myPage->readByte(5) == 'A');
    assert(buffer.pinPage(1, &myPage).ok());
    assert(myPage->readByte(5) == 'A');
    assert(buffer.pinPage(2, &myPage).ok());
    assert(buffer.pinPage(2, &myPage).ok());
    assert(myPage->readByte(5) == 'A');

    struct stat st;
    assert(stat(disk->filePath.c_str(), &st) != -1);
    assert(st.st_size == (PAGE_SIZE * 4));

    assert(buffer.pinPage(3, &myPage).is(Status::Code::BufferFull));
    assert(myPage->readByte(5) == 'A');

    assert(buffer.unpinPage(0).ok());

    assert(buffer.pinPage(3, &myPage).ok());
    assert(myPage->readByte(5) == 'A');

    assert(buffer.unpinPage(1).ok());
    assert(buffer.unpinPage(2).ok());
    assert(buffer.unpinPage(2).ok());
    assert(buffer.unpinPage(3).ok());

    /* Everything is unpinned now, one more is an error and changes nothing */
    assert(buffer.unpinPage(3).is(Status::Code::NegativePins));
    assert(buffer.getPinCount(3) == 0);

    delete page;
    disk->closeDB();
    disk->deleteDB();
    delete disk;
}

void testBufferFrees() {
    remove(freePath.c_str()); /* Clear leftovers from a crashed run */
    Disk *disk = new Disk(freePath);
    disk->deleteDB();

    assert(disk->createDB().ok());
    assert(disk->openDB().ok());

    /* createDB() makes page 0, allocate the rest */
    int32 id;
    for (int i = 1; i < 5; i++) {
        assert(disk->allocatePage(&id).ok());
    }

    Page *page = new Page();
    for (int i = 0; i < 5; i++) {
        assert(disk->writePage(i, page->getData()).ok());
    }

    Buffer buffer = Buffer(3, *disk);
    Page *myPage;

    /* Pages 0 and 1 get removed, 2-4 are left in the cache */
    for (int i = 0; i < 5; i++) {
        assert(buffer.pinPage(i, &myPage).ok());
        assert(buffer.unpinPage(i).ok());
    }
    assert(buffer.cache.size == 3);

    /* Leave one pinned too, the destructor should still free it */
    assert(buffer.pinPage(4, &myPage).ok());

    delete page;
    disk->closeDB();
    disk->deleteDB();
    delete disk;
}

void testNewPage() {
    Disk d(freePath);
    d.deleteDB();

    Buffer buffer(1, d);
    assert(d.createDB().ok());
    assert(d.openDB().ok());

    // buffer.dump();
    
    pid newPage;
    Page *p;

    Status s1 = buffer.newPageAndPin(newPage, &p);
    assert(s1.ok());

    // buffer.dump();
    Status s2 = buffer.newPageAndPin(newPage, &p);
    s2.describe();
    assert(s2.is(Status::Code::BufferFull));

    assert(d.closeDB().ok());
    assert(d.deleteDB().ok());
}

void testPinnedPage() {
    Disk d(freePath);
    d.deleteDB();

    d.createDB();
    d.openDB();
    Buffer buffer(1, d);

    // Test making a new one
    pid newPage;
    PinnedPage p = PinnedPage::newPage(&buffer, newPage);
    assert(p.getStatus().ok());
    assert(buffer.getPinCount(Key(newPage)) == 1);

    p.release();
    assert(buffer.getPinCount(Key(newPage)) == 0);

    // Then normally pinning that one
    PinnedPage p2(&buffer, Key(newPage));
    assert(p2.getStatus().ok());
    assert(buffer.getPinCount(Key(newPage)) == 1);
    p2.release();
    p2.release(); // test idempotent!
    assert(buffer.getPinCount(Key(newPage)) == 0);

    /* Test the pin being removed when exiting scope */
    {
        // Then normally pinning that one
        PinnedPage p3(&buffer, Key(newPage));
        assert(p3.getStatus().ok());
        assert(buffer.getPinCount(Key(newPage)) == 1);
    }
    assert(buffer.getPinCount(Key(newPage)) == 0);

    d.closeDB();
    d.deleteDB();
}

int main() {
    testLRUCacheSimple();
    testLRUCacheReplacement();
    testPins();
    testBufferFrees();
    testNewPage();
    testPinnedPage();
}