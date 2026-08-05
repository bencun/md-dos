#ifndef DOCUMENT_H
#define DOCUMENT_H

#include <stdio.h>

typedef unsigned long DocPos;
typedef unsigned long DocPageId;

#define DOC_PAGE_SIZE 4096U
#define DOC_CACHE_PAGES 8
#define DOC_NULL_PAGE 0xffffffffUL

typedef struct DocumentPage {
    DocPageId next;
    DocPageId prev;
    unsigned len;
    unsigned char data[DOC_PAGE_SIZE];
} DocumentPage;

typedef struct DocumentCache {
    DocumentPage page;
    DocPageId id;
    unsigned long stamp;
    int valid;
    int dirty;
} DocumentCache;

typedef struct Document {
    FILE *scratch;
    char scratch_name[128];
    DocPageId head;
    DocPageId pages;
    DocPos length;
    DocumentCache cache[DOC_CACHE_PAGES];
    unsigned long clock;
    DocPageId cursor_id;
    DocPageId cursor_prev;
    DocPos cursor_start;
    int cursor_valid;
    unsigned long revision;
    int last_error;
} Document;

void doc_init(Document *doc);
void doc_close(Document *doc);
int doc_new(Document *doc);
int doc_load(Document *doc, const char *filename);
int doc_save(Document *doc, const char *filename);
DocPos doc_len(const Document *doc);
int doc_get_byte(Document *doc, DocPos pos, char *ch);
unsigned doc_read(Document *doc, DocPos pos, char *data, unsigned len);
DocPos doc_read_line(Document *doc, DocPos pos, char *line, unsigned max_len,
                     unsigned *len);
DocPos doc_next_line(Document *doc, DocPos pos);
DocPos doc_prev_line(Document *doc, DocPos pos);
DocPos doc_line_start_before(Document *doc, DocPos pos);
DocPos doc_move_to_col(Document *doc, DocPos line_start, DocPos wanted_col);
int doc_insert(Document *doc, DocPos pos, const char *data, unsigned len);
int doc_delete(Document *doc, DocPos pos, DocPos len);
int doc_bytes_equal(Document *doc, DocPos pos, const char *data, unsigned len);
unsigned doc_free_kb(void);

#endif
