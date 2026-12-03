#pragma once

#include <page.hh>

#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <string>
#include <cstring>
#include <stdexcept>

enum class DiskStatus {
    OK,
    FileNotOpen,
    FileAlreadyExists,
    FileAlreadyOpen,
    IOError,
    ReadError,
    WriteError,
    InvalidPage
};

class Disk {
public:
    bool isOpen;
    int32 fd; /* File Descriptor of the instance's file */
    std::string filePath; /* file path of the DB file */
    pid numPages; /* Pages in the file, valid ids are [0, numPages) */

    Disk(std::string filePath);
    ~Disk();

    DiskStatus checkPageId(pid pageid);
    DiskStatus allocatePage(pid *outId);
    
    DiskStatus openDB();
    DiskStatus createDB();
    DiskStatus closeDB();
    DiskStatus deleteDB();
    DiskStatus readPage(pid pageid, byte *buf);
    DiskStatus writePage(pid pageid, byte *buf);
};