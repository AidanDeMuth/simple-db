#include <simpledb.hh>

#include <random>
#include <vector>
#include <map>
#include <deque>

/*
t_heapPageModel

Since a heap page has lots of different operations and cases, it is worth
making a full model test for. Unit tests are helpful to check each function's
correctness, but this is much better evidence that it's correct for real usage.

Runs <STEPS> iterations for <NUM_SEEDS> number of seeds and validates each
step against the model.
*/

constexpr int16 NUM_SEEDS = 100;
constexpr int16 STEPS = 2000;

/* Globals for error reporting */
int16 currentSeed;
int16 currentStep;
std::deque<std::string> recentOps;

std::uniform_int_distribution<int16> byteDist(0, 255);

enum Op { INSERT, UPDATE, DELETE, BAD_SLOT, COMPACT };
std::discrete_distribution<int> pickOp({40, 25, 25, 7, 3});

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

struct Model {
    int16 numSlots = 0;
    std::map<int16, std::vector<byte>> live;

    int16 liveBytes() {
        int32 sum = 0;
        for (auto &[slot, bytes] : live) {
            sum += bytes.size();
        }
        return sum;
    }

    int16 freeSpace() {
        return PAGE_SIZE - HEADER_SIZE - (numSlots * SLOT_SIZE) - liveBytes();
    }

    void trim() {
        while (numSlots > 0 && live.count(numSlots - 1) == 0) { numSlots--; }
    }

    Status expectedStatusFor(int16 k) const {
        if (k < 0 || k >= numSlots) { return STATUS(Status::Code::InvalidSlot, "Invalid Slot num"); }
        if (live.count(k)) { return Status(); }
        return STATUS(Status::Code::EmptySlot, "No status for empty slot");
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

/* Pick a random slot from the ones mapped */
int16 randomLiveSlot(std::mt19937 &rng, const Model &m) {
    assert(!m.live.empty());

    std::uniform_int_distribution<size_t> pick(0, m.live.size() - 1);
    auto it = std::next(m.live.begin(), pick(rng));
    return it->first;
}

/* Intentionally fetch a bad slot id (over, negative, dead) */
int16 randomBadSlot(std::mt19937 &rng, const Model &m) {
    std::vector<int16> dead;
    for (int16 k = 0; k < m.numSlots; k++) {
        if (m.live.count(k) == 0) { dead.push_back(k); }
    }

    std::uniform_int_distribution<int> kind(0, 2);
    int choice = kind(rng);

    // choose what kind of random op
    if (choice == 0 && !dead.empty()) {
        std::uniform_int_distribution<size_t> pick(0, dead.size() - 1);
        return dead[pick(rng)]; // dead in array
    }
    if (choice == 1) {
        std::uniform_int_distribution<int> neg(-100, -1);
        return neg(rng); // negative
    }
    
    std::uniform_int_distribution<int> past(m.numSlots, m.numSlots + 50);
    return past(rng); // at or past end of arr
}

/* Check invariants against the model */
void checkPage(HeapPage &hp, Page &p, Model &m) {
    INVARIANT_CHECK(p.readSlotCount() == m.numSlots, "Slot count mismatch");
    INVARIANT_CHECK(hp.getFreeSpace() == m.freeSpace(), "Free space mismatch");

    // Live records read back exactly
    std::vector<byte> buf(PAGE_SIZE);
    for (auto &[slot, bytes] : m.live) {
        int16 outLen = -1;
        Status st = hp.readRecord(slot, buf.data(), PAGE_SIZE, outLen);

        INVARIANT_CHECK(st.ok(), "live slot did not read back ok");
        INVARIANT_CHECK(outLen == (int16) bytes.size(), "record length mismatch");
        INVARIANT_CHECK(outLen == 0 || memcmp(buf.data(), bytes.data(), outLen) == 0,
                        "record contents mismatch");
    }

    // Slots without records are dead
    for (int16 k = 0; k < m.numSlots; k++) {
        if (m.live.count(k)) { continue; }

        int16 outLen;
        INVARIANT_CHECK(hp.readRecord(k, buf.data(), PAGE_SIZE, outLen).is(Status::Code::EmptySlot),
                        "dead slot did not read as EmptySlot");
    }
    int16 outLen; // One past should be invalid 
    INVARIANT_CHECK(hp.readRecord(m.numSlots, buf.data(), PAGE_SIZE, outLen).is(Status::Code::InvalidSlot),
                    "Slot after numSlots not InvalidSlot");

    // Bounds checks for all page items
    int16 freePtr = p.readFreePtr();
    INVARIANT_CHECK(freePtr >= HEADER_SIZE, "freePtr is inside of header");
    INVARIANT_CHECK(freePtr <= PAGE_SIZE - m.numSlots * SLOT_SIZE, "freePtr is in slot bytes");

    std::vector<Slot> slots;
    for (const auto &[slot, bytes] : m.live) {
        Slot s = hp.readSlot(slot);
        INVARIANT_CHECK(s.offset >= HEADER_SIZE, "record starts inside header");
        INVARIANT_CHECK(s.offset + s.length <= freePtr, "record extends past freePtr");
        slots.push_back(s);
    }

    std::sort(slots.begin(), slots.end(),
                [](const Slot &a, const Slot &b) { return a.offset < b.offset; });

    for (size_t i = 1; i < slots.size(); i++) {
        INVARIANT_CHECK(slots[i - 1].offset + slots[i - 1].length <= slots[i].offset,
                        "two live records overlap!");
    }
}

void doInsert(HeapPage &hp, Model &m, std::mt19937 &rng) {
    std::vector<byte> bytes = randomBytes(rng, randomLen(rng));
    int len = (int) bytes.size();

    Status expected;
    // Prediction
    if (len + SLOT_SIZE > PAGE_SIZE - HEADER_SIZE) {
        expected = STATUS(Status::Code::TooLarge, "");
    }
    else if (len + SLOT_SIZE > m.freeSpace()) {
        expected = STATUS(Status::Code::NoSpace, "");
    }
    else {
        expected = Status();
    }

    // Actually run it
    int16 slot;
    Status status = hp.insertRecord(bytes.data(), len, slot);
    char line[128];
    snprintf(line, sizeof(line), "step %d: insert len=%d -> status %d slot %d",
            currentStep, len, (int) status.getCode(), slot);
    recentOps.push_back(line);
    // printf("%s\n", line);

    // Compare and update model
    INVARIANT_CHECK(status.is(expected.getCode()), "status mistmatch");
    if (status.ok()) {
        INVARIANT_CHECK(slot == m.numSlots, "Slot number mismatch");
        m.live[slot] = bytes;
        m.numSlots += 1;
    }
}

void doUpdate(HeapPage &hp, Model &m, std::mt19937 &rng) {
    int k = randomLiveSlot(rng, m);
    std::vector<byte> old = m.live[k];
    std::vector<byte> bytes = randomBytes(rng, randomLen(rng));
    int len = (int) bytes.size();

    // Prediction
    Status expected;
    if (bytes.size() <= old.size() || bytes.size() <= m.freeSpace() + old.size()) {
        expected = Status();
    }
    else {
        expected = STATUS(Status::Code::NoSpace, "");
    }

    // Run
    Status actual = hp.updateRecord(k, bytes.data(), bytes.size());
    char line[128];
    snprintf(line, sizeof(line), "step %d: update slot=%d %d -> %d -> %d",
            currentStep, k, (int) old.size(), len, (int) actual.getCode());
    recentOps.push_back(line);
    // printf("%s\n", line);

    // Compare and update model
    INVARIANT_CHECK(expected.is(actual.getCode()), "status mismatch");
    if (actual.ok()) {
        m.live[k] = bytes;
    }
}

void doDelete(HeapPage &hp, Model &m, std::mt19937 &rng) {
    int k = randomLiveSlot(rng, m);
    // Predict
    
    // Run
    Status actual = hp.deleteRecord(k);
    char line[128];
    snprintf(line, sizeof(line), "step %d: delete slot=%d -> %d",
            currentStep, k, (int) actual.getCode());
    recentOps.push_back(line);
    // printf("%s\n", line);

    // Compare + update model
    INVARIANT_CHECK(actual.ok(), "status mismatch");
    m.live.erase(k);
    m.trim();
}

void doBadSlot(HeapPage &hp, Model &m, std::mt19937 &rng) {
    int k = randomBadSlot(rng, m);
    Status expected = m.expectedStatusFor(k);
    
    // Predict
    // Run
    std::uniform_int_distribution<int> which(0, 2);
    int choice = which(rng);

    Status status;
    if (choice == 0) {
        byte buf[16];
        int16 outLen;
        status = hp.readRecord(k, buf, sizeof(buf), outLen);
    }
    else if (choice == 1) {
        const byte data[4] = {1, 2, 3, 4};
        status = hp.updateRecord(k, data, sizeof(data));
    }
    else {
        status = hp.deleteRecord(k);
    }

    char line[128];
    snprintf(line, sizeof(line), "step %d: bad slot op=%d slot=%d -> status %d (expected %d)",
            currentStep, choice, k, (int) status.getCode(), (int) expected.getCode());
    recentOps.push_back(line);
    // printf("%s\n", line);

    // Compare + update model
    INVARIANT_CHECK(status.is(expected.getCode()), "bad slot status mismatch");
}

void doCompact(HeapPage &hp, Model &m) {
    // Predict
    // Run
    hp.compact();
    recentOps.push_back("compact()");
    // printf("compact()");
    // Compare + update model
}

void runRandomTest(int16 seed, int16 numSteps) {
    currentSeed = seed;
    recentOps.clear();
    Page p; HeapPage hp(&p); hp.init(0, INVALID_TABLE);
    Model m; 

    std::mt19937 rng(seed);

    // Pick a random operation on a weighted scale and validate against model
    for (int i = 0; i < numSteps; i++) {
        currentStep = i;

        Op op = static_cast<Op>(pickOp(rng));

        if ((op == UPDATE || op == DELETE) && m.live.empty()) {
            op = Op::INSERT;
        }

        switch (op) {
            case INSERT: doInsert(hp, m, rng); break;
            case UPDATE: doUpdate(hp, m, rng); break;
            case DELETE: doDelete(hp, m, rng); break;
            case BAD_SLOT: doBadSlot(hp, m, rng); break;
            case COMPACT: doCompact(hp, m); break;
        }

        checkPage(hp, p, m);
    }
}

int main(int argc, char **argv) {
    std::mt19937 rng(10000);

    if (argc > 1) {
        runRandomTest(std::stoi(argv[1]), STEPS);
        // printf("Seed %s passed.\n", argv[1]);
        return 0;
    }
    for (int seed = 0; seed < NUM_SEEDS; seed++) {
        runRandomTest(seed, STEPS);
    }
    // printf("All %d seeds passed.\n", NUM_SEEDS);
}