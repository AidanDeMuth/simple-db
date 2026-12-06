#include <simpledb.hh>

std::string path = "test/test_db_files/test_disk.txt";

void testCreateOpenClose() {
    remove(path.c_str());
    Disk *disk = new Disk(path);
    Status create = disk->createDB();
    assert(create.ok());

    assert(disk->createDB().is(Status::Code::FileAlreadyExists));

    struct stat st;
    assert(stat(disk->filePath.c_str(), &st) != -1);
    assert(st.st_size == PAGE_SIZE);

    Status open = disk->openDB();
    assert(open.is(Status::Code::OK));
    assert(disk->openDB().is(Status::Code::FileAlreadyOpen));

    assert(disk->fd != SYSERR);

    /* Can't delete a file that's still open */
    assert(disk->deleteDB().is(Status::Code::FileAlreadyOpen));

    Status close = disk->closeDB();
    assert(close.is(Status::Code::OK));

    Status remove = disk->deleteDB();
    assert(remove.ok());
    assert(stat(disk->filePath.c_str(), &st) == -1);

    delete disk;
}

void testReadAndWrite() {
    remove(path.c_str());
    Disk *disk = new Disk(path);
    assert(disk->createDB().ok());
    assert(disk->openDB().ok());

    Page p;
    p.data[5] = 'A';
    assert(disk->writePage(0, p.getData()).ok());
    Page q;
    assert(disk->readPage(0, q.getData()).ok());
    assert(q.data[5] == 'A');
    // q.dump();

    /* Closed DB can't be read or written */
    disk->closeDB();
    assert(disk->readPage(0, q.getData()).is(Status::Code::FileNotOpen));
    assert(disk->writePage(0, p.getData()).is(Status::Code::FileNotOpen));

    disk->deleteDB();
    delete disk;
}

/* Only pages that exist can be read or written, and allocatePage()
 * is how new ones get made
 */
void testPageBounds() {
    remove(path.c_str());
    Disk *disk = new Disk(path);
    assert(disk->createDB().ok());

    Page p;
    assert(disk->checkPageId(0).is(Status::Code::FileNotOpen));

    assert(disk->openDB().ok());
    assert(disk->numPages == 1); /* createDB() makes one page */

    assert(disk->checkPageId(0).ok());
    assert(disk->checkPageId(1).is(Status::Code::InvalidPage));
    assert(disk->checkPageId(-1).is(Status::Code::InvalidPage));
    assert(disk->writePage(1, p.getData()).is(Status::Code::InvalidPage));
    assert(disk->readPage(-1, p.getData()).is(Status::Code::InvalidPage));

    // Bound check!!!!!!
    assert(disk->readPage(1 << 20, p.getData()).is(Status::Code::InvalidPage));

    int32 id;
    assert(disk->allocatePage(&id).ok());
    assert(id == 1);
    assert(disk->numPages == 2);
    assert(disk->writePage(1, p.getData()).ok());

    struct stat st;
    assert(stat(disk->filePath.c_str(), &st) != -1);
    assert(st.st_size == (PAGE_SIZE * 2));

    /* numPages is rebuilt from the file size on open */
    disk->closeDB();
    assert(disk->numPages == 0);
    assert(disk->openDB().ok());
    assert(disk->numPages == 2);

    disk->closeDB();
    disk->deleteDB();
    delete disk;
}

int main() {
    testCreateOpenClose();
    testReadAndWrite();
    testPageBounds();
}