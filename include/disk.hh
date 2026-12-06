#pragma once

#include <page.hh>
#include <status.hh>

#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <string>
#include <cstring>
#include <stdexcept>

class Disk {
public:
    bool isOpen;
    int32 fd; /* File Descriptor of the instance's file */
    std::string filePath; /* file path of the DB file */
    pid numPages; /* Pages in the file, valid ids are [0, numPages) */

    Disk(std::string filePath);
    ~Disk();

    Status checkPageId(pid pageid);
    Status allocatePage(pid *outId);
    
    Status openDB();
    Status createDB();
    Status closeDB();
    Status deleteDB();
    Status readPage(pid pageid, byte *buf);
    Status writePage(pid pageid, byte *buf);
};