#ifndef SD_STORAGE_H
#define SD_STORAGE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FILE_CANDIDATES 15
#define FILE_ENCODED_SIZE 2041

typedef struct {
    char encoded[FILE_ENCODED_SIZE];
    char name[1021];
    char stamp[81];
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

typedef struct {
    bool included[FILE_CANDIDATES];
    size_t count;
    uint64_t bytes;
} FileSelection;

typedef enum { FILE_SELECTION_EMPTY, FILE_SELECTION_INVALID, FILE_SELECTION_OK } SelectionResult;

int scan_downloads(FileScan *scan);
int recycle_candidate(const FileScan *scan, size_t index);
int recycle_probe(void);
SelectionResult select_files(const char *input, const FileScan *scan, FileSelection *selection);
void print_candidates(const FileScan *scan);
void print_selected_files(const FileScan *scan, const FileSelection *selection);

#endif
