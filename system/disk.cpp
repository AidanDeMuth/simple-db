#include <disk.hh>

/* Compute in 64 bits so that a page offset is always guaranteed
 * to not overflow
 */
static off_t pageOffset(pid pageid) {
    return ((off_t) pageid) * PAGE_SIZE;
}

Disk::Disk(std::string filePath) {
    this->isOpen = false;
    this->filePath = filePath;
    this->fd = SYSERR; /* Default it to something invalid */
    this->numPages = 0;
}

Disk::~Disk() {
    if (this->fd != SYSERR) { close(this->fd); }
}

/* checkPageId()
 * pageid: page to validate
 *
 * A page is valid if the DB is open and the page exists in the file. New
 * pages must be created with allocatePage() before they can be read or written
 */
Status Disk::checkPageId(pid pageid) {
    if (!this->isOpen) { return STATUS(Status::Code::FileNotOpen, "call openDB()"); }
    if (pageid < 0 || pageid >= this->numPages) { 
        return STATUS(Status::Code::InvalidPage, "Page index %d out of bounds", pageid); 
    }

    return Status();
}

/* allocatePage()
 * outId: set to the id of the new page
 *
 * Only way to change the size of the file
 */
Status Disk::allocatePage(pid *outId) {
    if (!this->isOpen) { return STATUS(Status::Code::FileNotOpen, "call openDB() first"); }

    // Default a page, set it right at the end of the file
    byte buf[PAGE_SIZE] = {0};
    ssize_t bytes = pwrite(this->fd, buf, PAGE_SIZE, pageOffset(this->numPages));
    if (bytes != PAGE_SIZE) {
        perror("pwrite");
        return STATUS(Status::Code::IOError, "Error extending file size");
    }

    *outId = this->numPages;
    this->numPages++;
    return Status();
}

Status Disk::openDB() {
    if (this->isOpen) { return STATUS(Status::Code::FileAlreadyOpen, "File %s already open", filePath.c_str()); } // error already open?

    this->fd = open(this->filePath.c_str(), O_RDWR, 0666);
    if (this->fd == SYSERR) { 
        perror("open");
        return STATUS(Status::Code::IOError, "Failed to open database file %s", filePath.c_str());
    }

    /* Work out how many pages the file already has so we know where to
       allocate the next ones */
    struct stat st;
    if (fstat(this->fd, &st) == SYSERR) {
        perror("fstat");
        close(this->fd);
        this->fd = SYSERR;
        return STATUS(Status::Code::IOError, "Failed to read file stat for %s", filePath.c_str());
    }
    this->numPages = st.st_size / PAGE_SIZE;

    this->isOpen = true;
    return Status();
}

Status Disk::createDB() {
    // Don't create if the file already exists
    if (access(this->filePath.c_str(), F_OK) != SYSERR) {
        // printf("\n%d\n", access(this->filePath.c_str(), F_OK));
        return STATUS(Status::Code::FileAlreadyExists, "File %s already exists", filePath.c_str());
    }
    
    // Create a new, empty file with r/w
    int32 newFd = open(this->filePath.c_str(), O_RDWR | O_CREAT, 0666);
    if (newFd == SYSERR) {
        perror("open");
        return STATUS(Status::Code::IOError, "Failed to create file %s", filePath.c_str());
    }
    close(newFd);

    // Formally open so we can allocate a page
    Status openCheck = openDB();
    if (!openCheck.is(Status::Code::OK)) { return openCheck; }

    int32 initPage;
    Status pageCheck = allocatePage(&initPage);
    closeDB();

    return pageCheck;
}

Status Disk::closeDB() {
    if (this->fd != SYSERR) { close(this->fd); }

    this->fd = SYSERR;
    this->isOpen = false;
    this->numPages = 0;

    return Status();
}

Status Disk::deleteDB() {
    if (this->isOpen) { return STATUS(Status::Code::FileAlreadyOpen, "Close file %s to delete", filePath.c_str()); }

    if (remove(this->filePath.c_str()) == SYSERR) {
        return STATUS(Status::Code::IOError, "Failed to delete file %s", filePath.c_str());
    }

    return Status();
}

Status Disk::readPage(pid pageid, byte *buf) {
    Status check = this->checkPageId(pageid);
    if (!check.is(Status::Code::OK)) { return check; }

    ssize_t bytes = pread(this->fd, buf, PAGE_SIZE, pageOffset(pageid));

    if (bytes == SYSERR) { 
        return STATUS(Status::Code::IOError, "Failed to read page id %d from file %s", pageid, filePath.c_str()); 
    }

    if (bytes < PAGE_SIZE) {
        return STATUS(Status::Code::Corrupt, "Read %d bytes from page %d from file %s. Expected %d",
                        bytes, pageid, filePath.c_str(), PAGE_SIZE);
    }

    return Status();
}

/* writePage()
 * 
 * pwrite is NOT safe in that it can increase the file size if a large input
 * is given. We should verify that the pageid is within the number of pages 
 * managed by the database.
 */
Status Disk::writePage(pid pageid, byte *buf) {
    Status check = this->checkPageId(pageid);
    if (!check.is(Status::Code::OK)) { return check; }

    ssize_t bytes = pwrite(this->fd, buf, PAGE_SIZE, pageOffset(pageid));

    if (bytes == SYSERR) {
        perror("pwrite");
        return STATUS(Status::Code::IOError, "Failed to write to page %d in file %s",
                        pageid, filePath.c_str());
    }

    return Status();
}