#ifndef SD_STORAGE_H
#define SD_STORAGE_H
#include <stddef.h>
#include <stdint.h>

#define FILE_CANDIDATES 15
#define FILE_ENCODED_SIZE 2041

typedef struct {
    char encoded[FILE_ENCODED_SIZE];
    char name[1021];
    char stamp[73];
    char modified[20];
    uint64_t bytes;
} FileCandidate;

typedef struct {
    char root_encoded[FILE_ENCODED_SIZE];
    char root[1021];
    FileCandidate items[FILE_CANDIDATES];
    size_t count;
    unsigned seen, skipped, bounded;
} FileScan;

int scan_downloads(FileScan *scan);
int recycle_candidate(const FileScan *scan, size_t index);
int recycle_probe(void);
void print_candidates(const FileScan *scan);

#endif
