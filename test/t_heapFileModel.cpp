#include <simpledb.hh>

#include <random>
#include <vector>
#include <map>
#include <deque>
#include <set>

#include <memory>

/* 
t_heapFileModel
 
Model test for Heap File operations.

Runs <STEPS> iterations for <NUM_SEEDS> number of seeds and validates each
step against the model.
*/

std::string filePath = "test/test_db_files/heap_file_model.txt";

constexpr int NUM_SEEDS = 20;
constexpr int STEPS = 1000;

constexpr int BUFFER_FRAMES = 4;

/* Globals for error reporting */
int currentSeed;
int currentStep;
std::deque<std::string> recentOps;

std::uniform_int_distribution<int16> byteDist(0, 255);

enum Op { READ, INSERT, UPDATE, DELETE, BAD_RID, REOPEN };
std::discrete_distribution<int> pickOp({20, 50, 10, 10, 7, 3});

/* Prints the "stack" then aborts */
void reportFailure(const char *cond, const char *msg,
                                const char *file, int line) {
    fprintf(stderr, "%s:%d: TEST FAILED: %s (%s)\n", file, line, cond, msg);
    fprintf(stderr, "Seed: %d, Step: %d\n", currentSeed, currentStep);
    fprintf(stderr, "Last %zu operations:\n", recentOps.size());
    for (const std::string &op : recentOps) {
        fprintf(stderr, "\t%s", op.c_str());
    }
    abort();
}

#define INVARIANT_CHECK(cond, msg) \
    do { \
        if (!(cond)) { reportFailure(#cond, msg, __FILE__, __LINE__); } \
    } while (0)

struct DB {
    Disk disk{filePath};
    std::unique_ptr<Buffer> buffer;
    std::unique_ptr<HeapFile> hf;
    pid start;
    tid tableId;
};

struct Model {
    std::map<RID, std::vector<byte>> live;
    std::set<RID> dead;

    // Update the model itself
    void inserted(RID rid, const std::vector<byte> &bytes) {
        INVARIANT_CHECK(live.count(rid) == 0, "Insert op added the same RID twice!");
        live[rid] = bytes;
        dead.erase(rid);
    }
    void updated(RID oldRID, RID newRID, const std::vector<byte> &bytes) {
        if (oldRID == newRID) {
            live[oldRID] = bytes;
            return;
        }
        live.erase(oldRID);
        dead.insert(oldRID);
        inserted(newRID, bytes);
    }
    void deleted(RID rid) {
        live.erase(rid);
        dead.insert(rid);
    }
};

/* Pick random record length */
int16 randomLen(std::mt19937 &rng) {
    // 80% small records, 20% large
    bool l = std::bernoulli_distribution(0.8)(rng);
    if (l) {
        return (std::uniform_int_distribution<int16>(1, 50))(rng);
    }
    else {
        return (std::uniform_int_distribution<int16>(200, 500))(rng);
    }
}

/* Random vector of bytes */
std::vector<byte> randomBytes(std::mt19937 &rng, int16 len) {
    std::vector<byte> v(len);

    for (size_t i = 0; i < v.size(); i++) {
        v[i] = static_cast<byte>(byteDist(rng));
    }

    return v;
}

/* Pick a random record from the ones mapped */
RID randomLiveRecord(std::mt19937 &rng, const Model &m) {
    assert(!m.live.empty());

    std::uniform_int_distribution<size_t> pick(0, m.live.size() - 1);
    auto it = std::next(m.live.begin(), pick(rng));
    return it->first;
}

RID randomBadRecord(std::mt19937 &rng, const Model &m, pid numPages) {
    std::uniform_int_distribution<int> kind(0, 3);
    std::uniform_int_distribution<int> slot(0, 50);

    switch (kind(rng)) {
        // Was real, then deleted
        case 0:
            if (!m.dead.empty()) {
                std::uniform_int_distribution<size_t> pick(0, m.dead.size() - 1);
                return *std::next(m.dead.begin(), pick(rng));
            }
            break;
        case 1: {
        // Past end of file
            std::uniform_int_distribution<int> past(numPages, numPages + 10);
            return RID{(pid) past(rng), (int16) slot(rng)};
        }
        case 2: {
            std::uniform_int_distribution<int> neg(-100, -1);
            return RID{(pid) neg(rng), (int16) slot(rng)};
        }
        case 3: 
            if (!m.live.empty()) {
                return RID{randomLiveRecord(rng, m).pageId, 1000}; 
            }
            break;
    }

    return RID{0, 0};
}

void openFresh(DB &db, tid tableId) {
    db.disk.deleteDB();
    CHECK(db.disk.createDB().ok(), "create");
    CHECK(db.disk.openDB().ok(), "open");
    db.buffer = std::make_unique<Buffer>(BUFFER_FRAMES, db.disk);
    CHECK(HeapFile::createHeap(*db.buffer, tableId, db.start).ok(), "createHeap");
    db.hf = std::make_unique<HeapFile>(db.start, tableId, *db.buffer);
    db.tableId = tableId;
}

void closeAll(DB &db) {
    INVARIANT_CHECK(db.buffer->getTotalPins() == 0, "pins left at end of seed");
    INVARIANT_CHECK(db.buffer->flush().ok(), "flush failed");

    db.hf.reset();
    db.buffer.reset();

    INVARIANT_CHECK(db.disk.closeDB().ok(), "close failed");
    db.disk.deleteDB();
}

/* Checker, validates invariants each iteration */
void checkFile(DB &db, Model &m) {
    std::vector<byte> buf(PAGE_SIZE);

    // Live records read back correct
    for (const auto &[rid, expected] : m.live) {
        int16 len = -1;
        Status s = db.hf->readRecord(rid, buf.data(), PAGE_SIZE, len);
        INVARIANT_CHECK(s.ok(), "Live RID did not read back");
        INVARIANT_CHECK(len == (int16) expected.size(), "record length mismatch");
        INVARIANT_CHECK(len == 0 || memcmp(buf.data(), expected.data(), len) == 0, "content mismatch");
    }

    for (const RID &rid : m.dead) {
        int16 len;
        Status s = db.hf->readRecord(rid, buf.data(), PAGE_SIZE, len);

        if (!s.is(Status::Code::NotFound)) {
            fprintf(stderr, "dead (%d,%d) read -> code %d\n", rid.pageId, rid.slotNum, (int) s.getCode());
        }
        INVARIANT_CHECK(s.is(Status::Code::NotFound), "dead RID still reads back");
    }

    INVARIANT_CHECK(db.buffer->getTotalPins() == 0, "pins leaked");
}

/* Operations to be chosen randomly */
// choose inputs, run, log, check status, update
void doInsert(DB &db, Model &m, std::mt19937 &rng) {
    std::vector<byte> bytes = randomBytes(rng, randomLen(rng));

    int16 len = (int16) bytes.size();

    // Run
    RID rid{INVALID_PAGE, -1};
    Status s = db.hf->insertRecord(bytes.data(), len, rid);

    // Log
    char line[128];
    snprintf(line, sizeof(line), "step %d: insert len=%d -> status %d rid=(%d, %d)\n",
                currentStep, len, (int) s.getCode(), rid.pageId, rid.slotNum);
    recentOps.push_back(line);


    // CHECK
    INVARIANT_CHECK(s.ok(), "insert failed");
    INVARIANT_CHECK(rid.pageId != INVALID_PAGE, "insert returned no RID");


    // Update model
    m.inserted(rid, bytes);
}
void doRead(DB &db, Model &m, std::mt19937 &rng) {
    RID rid = randomLiveRecord(rng, m);
    const std::vector<byte> &expected = m.live.at(rid);

    // RUN
    std::vector<byte> bytes(PAGE_SIZE);
    int16 recLen = -1;
    Status s = db.hf->readRecord(rid, bytes.data(), PAGE_SIZE, recLen);

    // Log
    char line[128];
    snprintf(line, sizeof(line), "step %d: read rid=(%d, %d) -> status %d\n",
                currentStep, rid.pageId, rid.slotNum, (int) s.getCode());
    recentOps.push_back(line);

    // CHECK
    INVARIANT_CHECK(s.ok(), "HF read failed");
    INVARIANT_CHECK(recLen == (int16) expected.size(), "Record lengths do not match");
    INVARIANT_CHECK(recLen == 0 || memcmp(bytes.data(), expected.data(), recLen) == 0, "Records do not match");

    // Update Model
}
void doUpdate(DB &db, Model &m, std::mt19937 &rng) {
    // Get Random and expcted
    RID oldRID = randomLiveRecord(rng, m);
    int16 oldLen = (int16) m.live.at(oldRID).size();

    std::vector<byte> bytes = randomBytes(rng, randomLen(rng));
    int16 len = (int16) bytes.size();

    // RUN
    RID newRID{INVALID_PAGE, -1};
    Status s = db.hf->updateRecord(oldRID, bytes.data(), len, newRID);
    bool moved = !(newRID == oldRID);

    // Log
    char line[160];
    snprintf(line, sizeof(line), "step %d: update rid=(%d, %d) len %d -> %d -> status %d newRid=(%d, %d)%s\n",
            currentStep, oldRID.pageId, oldRID.slotNum, oldLen, len, (int) s.getCode(),
        newRID.pageId, newRID.slotNum, moved ? " MOVED" : "");
    recentOps.push_back(line);

    // Compare expected to random
    INVARIANT_CHECK(s.ok(), "update failed");
    INVARIANT_CHECK(newRID.pageId != INVALID_PAGE, "update returned no RID");
    INVARIANT_CHECK(!(moved && len <= oldLen), "update moved a record that didn't grow");

    if (moved) {
        std::vector<byte> buf(PAGE_SIZE);
        int16 outLen;
        Status r = db.hf->readRecord(oldRID, buf.data(), PAGE_SIZE, outLen);
        INVARIANT_CHECK(r.is(Status::Code::NotFound), "old RID still readable after move");
    }

    // Update model
    m.updated(oldRID, newRID, bytes);
}
void doDelete(DB &db, Model &m, std::mt19937 &rng) {
    // Choose
    RID rid = randomLiveRecord(rng, m);

    // Run 
    Status s = db.hf->deleteRecord(rid);

    // Log
    char line[128];
    snprintf(line, sizeof(line), "step %d: delete rid=(%d, %d) -> status %d\n",
            currentStep, rid.pageId, rid.slotNum, (int) s.getCode());
    recentOps.push_back(line);

    // CHECK
    INVARIANT_CHECK(s.ok(), "delete failed");

    std::vector<byte> buf(PAGE_SIZE);
    int16 len;
    Status r = db.hf->readRecord(rid, buf.data(), PAGE_SIZE, len);


    INVARIANT_CHECK(r.is(Status::Code::NotFound), "delete RID still reads");
    // Update model

    m.deleted(rid);
}
void doBadRID(DB &db, Model &m, std::mt19937 &rng) {
    // Choose
    RID rid = randomBadRecord(rng, m, db.disk.numPages);
    INVARIANT_CHECK(m.live.count(rid) == 0, "test bug: chose live RID as bad one");

    std::uniform_int_distribution<int> which(0, 2);
    int choice = which(rng);

    // Run 
    Status s;
    std::vector<byte> buf(PAGE_SIZE);
    if (choice == 0) {
        int16 len;
        s = db.hf->readRecord(rid, buf.data(), PAGE_SIZE, len);
    }
    else if (choice == 1) {
        const byte data[4] = {1, 2, 3, 4};
        RID newRID = {INVALID_PAGE, -1};
        s = db.hf->updateRecord(rid, data, sizeof(data), newRID);
    }
    else {
        s = db.hf->deleteRecord(rid);
    }

    // Log
    const char *opName[] = {"read", "update", "delete"};
    char line[128];
    snprintf(line, sizeof(line), "step %d: bad %s rid=(%d, %d) -> status %d\n",
            currentStep, opName[choice], rid.pageId, rid.slotNum, (int) s.getCode());
    recentOps.push_back(line);

    // CHECK
    INVARIANT_CHECK(s.is(Status::Code::NotFound), "bad RID did not return NotFound");

    // Update model
}
void doReopen(DB &db, Model &m, std::mt19937 &rng) {
    char line[64];
    snprintf(line, sizeof(line), "step %d: reopen\n", currentStep);
    recentOps.push_back(line);

    INVARIANT_CHECK(db.buffer->getTotalPins() == 0, "pins held before reopen");

    Status s = db.buffer->flush();
    INVARIANT_CHECK(s.ok(), "flush before reopen failed");

    db.hf.reset();
    db.buffer.reset();

    s = db.disk.closeDB();
    INVARIANT_CHECK(s.ok(), "close failed");

    s = db.disk.openDB();
    INVARIANT_CHECK(s.ok(), "reopen failed");

    db.buffer = std::make_unique<Buffer>(BUFFER_FRAMES, db.disk);
    db.hf = std::make_unique<HeapFile>(db.start, db.tableId, *db.buffer);
}

void runRandomTest(int seed, int numSteps) {
    currentSeed = seed;
    recentOps.clear();

    tid tableId = 1;
    DB db;
    openFresh(db, tableId);
    Model m;
    std::mt19937 rng(seed);
    

    // Pick a random operation on a weighted scale and validate against model
    for (int i = 0; i < numSteps; i++) {
        currentStep = i;

        Op op = static_cast<Op>(pickOp(rng));

        if ((op == READ || op == UPDATE || op == DELETE) && m.live.empty()) {
            op = Op::INSERT;
        }

        switch (op) {
            case READ: doRead(db, m, rng); break;
            case INSERT: doInsert(db, m, rng); break;
            case UPDATE: doUpdate(db, m, rng); break;
            case DELETE: doDelete(db, m, rng); break;
            case BAD_RID: doBadRID(db, m, rng); break;
            case REOPEN: doReopen(db, m, rng); break;
        }

        checkFile(db, m);
    }

    db.hf->dump();
    printf("Nump pages: %d\n", db.disk.numPages);

    std::set<pid> walked;
    INVARIANT_CHECK(db.hf->checkFile(&walked).ok(), "heap integrity");
    INVARIANT_CHECK((pid) walked.size() == db.disk.numPages - 1, "page not reachable from heap chain");
    closeAll(db);
}

int main(int argc, char **argv) {
    if (argc > 1) {
        runRandomTest(std::stoi(argv[1]), STEPS);
        printf("Seed %s passed.\n", argv[1]);
        return 0;
    }
    for (int seed = 0; seed < NUM_SEEDS; seed++) {
        printf("running seed: %d\n", seed);
        runRandomTest(seed, STEPS);
    }
    printf("All %d seeds passed.\n", NUM_SEEDS);
}