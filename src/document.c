#include "document.h"

#include <dos.h>
#include <stdlib.h>
#include <string.h>

#define DOC_HEADER_SIZE 16L
#define DOC_ERROR_NONE 0
#define DOC_ERROR_IO 1
#define DOC_ERROR_DISK_FULL 2
#define DOC_ERROR_RANGE 3

typedef struct PageLoc {
    DocPageId id;
    DocPageId prev;
    DocPos page_start;
    unsigned offset;
} PageLoc;

static DocumentPage write_page;
static unsigned char io_buf[DOC_PAGE_SIZE];
static char save_tmp_name[128];
static char save_backup_name[128];
static char scratch_find_name[128];
static char scratch_delete_name[128];
static unsigned long revision_clock = 0;

static void bump_revision(Document *doc)
{
    doc->revision = ++revision_clock;
}

static long page_file_offset(DocPageId id)
{
    return DOC_HEADER_SIZE + ((long)id * (long)sizeof(DocumentPage));
}

static unsigned directory_prefix_len(const char *path)
{
    const char *p;
    unsigned prefix = 0;

    if (path == NULL) {
        return 0;
    }
    for (p = path; *p != '\0'; ++p) {
        if (*p == '\\' || *p == '/') {
            prefix = (unsigned)(p - path) + 1;
        }
    }
    if (prefix == 0 && path[0] != '\0' && path[1] == ':') {
        prefix = 2;
    }
    return prefix;
}

static int make_near_name(char *output, unsigned output_cap,
                          const char *near_path, const char *prefix,
                          unsigned number, const char *extension)
{
    unsigned path_len = directory_prefix_len(near_path);

    if (path_len + strlen(prefix) + strlen(extension) + 5 >= output_cap) {
        return 0;
    }
    if (path_len > 0) {
        memcpy(output, near_path, path_len);
    }
    sprintf(output + path_len, "%s%03u.%s", prefix, number, extension);
    return 1;
}

static int path_exists(const char *path)
{
    struct find_t found;
    unsigned result;

    result = _dos_findfirst(path,
                            _A_NORMAL | _A_RDONLY | _A_HIDDEN |
                            _A_SYSTEM | _A_SUBDIR | _A_ARCH,
                            &found);
    if (result != 0) {
        return 0;
    }
    _dos_findclose(&found);
    return 1;
}

static int is_scratch_basename(const char *name)
{
    return strlen(name) == 10 &&
           (name[0] == 'M' || name[0] == 'm') &&
           (name[1] == 'D' || name[1] == 'd') &&
           (name[2] == 'D' || name[2] == 'd') &&
           name[3] >= '0' && name[3] <= '9' &&
           name[4] >= '0' && name[4] <= '9' &&
           name[5] >= '0' && name[5] <= '9' &&
           name[6] == '.' &&
           (name[7] == 'T' || name[7] == 't') &&
           (name[8] == 'M' || name[8] == 'm') &&
           (name[9] == 'P' || name[9] == 'p');
}

static void cleanup_scratch_files_near(const char *near_path)
{
    struct find_t found;
    unsigned path_len = directory_prefix_len(near_path);
    unsigned result;

    if (path_len + 11 > sizeof(scratch_find_name)) {
        return;
    }
    if (path_len > 0) {
        memcpy(scratch_find_name, near_path, path_len);
    }
    strcpy(scratch_find_name + path_len, "MDD???.TMP");

    result = _dos_findfirst(scratch_find_name,
                            _A_NORMAL | _A_RDONLY | _A_HIDDEN |
                            _A_SYSTEM | _A_ARCH,
                            &found);
    if (result != 0) {
        return;
    }
    while (result == 0) {
        if (is_scratch_basename(found.name) &&
            path_len + strlen(found.name) < sizeof(scratch_delete_name)) {
            if (path_len > 0) {
                memcpy(scratch_delete_name, near_path, path_len);
            }
            strcpy(scratch_delete_name + path_len, found.name);
            remove(scratch_delete_name);
        }
        result = _dos_findnext(&found);
    }
    _dos_findclose(&found);
}

static void make_scratch_name(Document *doc, const char *near_path)
{
    unsigned i;

    for (i = 0; i < 1000; ++i) {
        if (!make_near_name(doc->scratch_name, sizeof(doc->scratch_name),
                            near_path, "MDD", i, "TMP")) {
            return;
        }
        if (!path_exists(doc->scratch_name)) {
            doc->scratch = fopen(doc->scratch_name, "w+b");
            return;
        }
    }
}

void doc_init(Document *doc)
{
    int i;

    doc->scratch = NULL;
    doc->scratch_name[0] = '\0';
    doc->head = DOC_NULL_PAGE;
    doc->pages = 0;
    doc->length = 0;
    doc->clock = 0;
    doc->cursor_id = DOC_NULL_PAGE;
    doc->cursor_prev = DOC_NULL_PAGE;
    doc->cursor_start = 0;
    doc->cursor_valid = 0;
    bump_revision(doc);
    doc->last_error = DOC_ERROR_NONE;
    for (i = 0; i < DOC_CACHE_PAGES; ++i) {
        doc->cache[i].id = DOC_NULL_PAGE;
        doc->cache[i].stamp = 0;
        doc->cache[i].valid = 0;
        doc->cache[i].dirty = 0;
    }
}

static int flush_cache_slot(Document *doc, int slot)
{
    DocumentCache *cache = &doc->cache[slot];

    if (!cache->valid || !cache->dirty) {
        return 1;
    }
    if (fseek(doc->scratch, page_file_offset(cache->id), SEEK_SET) != 0) {
        doc->last_error = DOC_ERROR_IO;
        return 0;
    }
    if (fwrite(&cache->page, sizeof(DocumentPage), 1, doc->scratch) != 1) {
        doc->last_error = DOC_ERROR_DISK_FULL;
        return 0;
    }
    cache->dirty = 0;
    return 1;
}

static int flush_all(Document *doc)
{
    int i;

    for (i = 0; i < DOC_CACHE_PAGES; ++i) {
        if (!flush_cache_slot(doc, i)) {
            return 0;
        }
    }
    fflush(doc->scratch);
    return 1;
}

static int find_cache_slot(Document *doc, DocPageId id)
{
    int i;

    for (i = 0; i < DOC_CACHE_PAGES; ++i) {
        if (doc->cache[i].valid && doc->cache[i].id == id) {
            return i;
        }
    }
    return -1;
}

static int choose_cache_slot(Document *doc)
{
    int i;
    int best = 0;
    unsigned long best_stamp = doc->cache[0].stamp;

    for (i = 0; i < DOC_CACHE_PAGES; ++i) {
        if (!doc->cache[i].valid) {
            return i;
        }
        if (doc->cache[i].stamp < best_stamp) {
            best_stamp = doc->cache[i].stamp;
            best = i;
        }
    }
    return best;
}

static DocumentPage *load_page(Document *doc, DocPageId id, int for_write)
{
    int slot;

    slot = find_cache_slot(doc, id);
    if (slot < 0) {
        slot = choose_cache_slot(doc);
        if (!flush_cache_slot(doc, slot)) {
            return NULL;
        }
        if (fseek(doc->scratch, page_file_offset(id), SEEK_SET) != 0) {
            doc->last_error = DOC_ERROR_IO;
            return NULL;
        }
        if (fread(&doc->cache[slot].page, sizeof(DocumentPage), 1,
                  doc->scratch) != 1) {
            doc->last_error = DOC_ERROR_IO;
            return NULL;
        }
        doc->cache[slot].id = id;
        doc->cache[slot].valid = 1;
        doc->cache[slot].dirty = 0;
    }

    doc->cache[slot].stamp = ++doc->clock;
    if (for_write) {
        doc->cache[slot].dirty = 1;
    }
    return &doc->cache[slot].page;
}

static DocPageId append_page(Document *doc, const unsigned char *data,
                             unsigned len)
{
    DocPageId id;

    if (len > DOC_PAGE_SIZE) {
        len = DOC_PAGE_SIZE;
    }

    id = doc->pages;
    write_page.next = DOC_NULL_PAGE;
    write_page.prev = DOC_NULL_PAGE;
    write_page.len = len;
    if (len > 0 && data != NULL) {
        memcpy(write_page.data, data, len);
    }

    if (fseek(doc->scratch, page_file_offset(id), SEEK_SET) != 0) {
        doc->last_error = DOC_ERROR_IO;
        return DOC_NULL_PAGE;
    }
    if (fwrite(&write_page, sizeof(DocumentPage), 1, doc->scratch) != 1) {
        doc->last_error = DOC_ERROR_DISK_FULL;
        return DOC_NULL_PAGE;
    }
    ++doc->pages;
    return id;
}

static int set_next(Document *doc, DocPageId id, DocPageId next)
{
    DocumentPage *page;

    page = load_page(doc, id, 1);
    if (page == NULL) {
        return 0;
    }
    page->next = next;
    return 1;
}

static int set_prev(Document *doc, DocPageId id, DocPageId prev)
{
    DocumentPage *page;

    if (id == DOC_NULL_PAGE) {
        return 1;
    }
    page = load_page(doc, id, 1);
    if (page == NULL) {
        return 0;
    }
    page->prev = prev;
    return 1;
}

static int locate_pos(Document *doc, DocPos pos, PageLoc *loc)
{
    DocPageId prev = DOC_NULL_PAGE;
    DocPageId id = doc->head;
    DocPos start = 0;
    DocumentPage *page;

    if (pos > doc->length) {
        doc->last_error = DOC_ERROR_RANGE;
        return 0;
    }

    if (doc->cursor_valid && doc->cursor_id != DOC_NULL_PAGE) {
        page = load_page(doc, doc->cursor_id, 0);
        if (page == NULL) {
            return 0;
        }
        if (pos >= doc->cursor_start &&
            (pos < doc->cursor_start + page->len ||
             (pos == doc->length && page->next == DOC_NULL_PAGE))) {
            loc->id = doc->cursor_id;
            loc->prev = doc->cursor_prev;
            loc->page_start = doc->cursor_start;
            loc->offset = (unsigned)(pos - doc->cursor_start);
            if (loc->offset > page->len) {
                loc->offset = page->len;
            }
            return 1;
        }
        if (pos >= doc->cursor_start) {
            prev = doc->cursor_id;
            id = page->next;
            start = doc->cursor_start + page->len;
        } else {
            id = doc->cursor_id;
            start = doc->cursor_start;
            while (id != DOC_NULL_PAGE && pos < start) {
                page = load_page(doc, id, 0);
                if (page == NULL || page->prev == DOC_NULL_PAGE) {
                    id = doc->head;
                    prev = DOC_NULL_PAGE;
                    start = 0;
                    break;
                }
                id = page->prev;
                page = load_page(doc, id, 0);
                if (page == NULL) {
                    return 0;
                }
                start -= page->len;
            }
            if (id != DOC_NULL_PAGE && start != 0) {
                page = load_page(doc, id, 0);
                if (page == NULL) {
                    return 0;
                }
                prev = page->prev;
            }
        }
    }

    while (id != DOC_NULL_PAGE) {
        page = load_page(doc, id, 0);
        if (page == NULL) {
            return 0;
        }
        if (pos < start + page->len ||
            (pos == doc->length && page->next == DOC_NULL_PAGE)) {
            loc->id = id;
            loc->prev = prev;
            loc->page_start = start;
            loc->offset = (unsigned)(pos - start);
            if (loc->offset > page->len) {
                loc->offset = page->len;
            }
            doc->cursor_id = id;
            doc->cursor_prev = prev;
            doc->cursor_start = start;
            doc->cursor_valid = 1;
            return 1;
        }
        start += page->len;
        prev = id;
        id = page->next;
    }

    loc->id = DOC_NULL_PAGE;
    loc->prev = prev;
    loc->page_start = start;
    loc->offset = 0;
    doc->cursor_valid = 0;
    return 1;
}

void doc_close(Document *doc)
{
    if (doc->scratch != NULL) {
        flush_all(doc);
        fclose(doc->scratch);
        doc->scratch = NULL;
    }
    if (doc->scratch_name[0] != '\0') {
        remove(doc->scratch_name);
        cleanup_scratch_files_near(doc->scratch_name);
        doc->scratch_name[0] = '\0';
    }
    doc_init(doc);
}

static int doc_new_near(Document *doc, const char *near_path)
{
    doc_close(doc);
    doc_init(doc);
    make_scratch_name(doc, near_path);
    if (doc->scratch == NULL) {
        doc->last_error = DOC_ERROR_IO;
        return 0;
    }
    return 1;
}

int doc_new(Document *doc)
{
    return doc_new_near(doc, NULL);
}

static int append_to_tail(Document *doc, DocPageId *tail,
                          const unsigned char *data, unsigned len)
{
    DocPageId id;

    id = append_page(doc, data, len);
    if (id == DOC_NULL_PAGE) {
        return 0;
    }
    if (doc->head == DOC_NULL_PAGE) {
        doc->head = id;
    }
    if (*tail != DOC_NULL_PAGE && !set_next(doc, *tail, id)) {
        return 0;
    }
    if (*tail != DOC_NULL_PAGE && !set_prev(doc, id, *tail)) {
        return 0;
    }
    *tail = id;
    doc->length += len;
    doc->cursor_valid = 0;
    return 1;
}

int doc_load(Document *doc, const char *filename)
{
    FILE *fp;
    size_t n;
    DocPageId tail = DOC_NULL_PAGE;

    fp = fopen(filename, "rb");
    if (fp == NULL) {
        return 0;
    }
    if (!doc_new_near(doc, filename)) {
        fclose(fp);
        return 0;
    }

    while ((n = fread(io_buf, 1, DOC_PAGE_SIZE, fp)) > 0) {
        if (!append_to_tail(doc, &tail, io_buf, (unsigned)n)) {
            fclose(fp);
            return 0;
        }
    }
    fclose(fp);

    if (doc->head == DOC_NULL_PAGE) {
        if (!append_to_tail(doc, &tail, NULL, 0)) {
            return 0;
        }
    }

    return flush_all(doc);
}

DocPos doc_len(const Document *doc)
{
    return doc->length;
}

int doc_get_byte(Document *doc, DocPos pos, char *ch)
{
    PageLoc loc;
    DocumentPage *page;

    if (pos >= doc->length) {
        return 0;
    }
    if (!locate_pos(doc, pos, &loc) || loc.id == DOC_NULL_PAGE) {
        return 0;
    }
    page = load_page(doc, loc.id, 0);
    if (page == NULL || loc.offset >= page->len) {
        return 0;
    }
    *ch = (char)page->data[loc.offset];
    return 1;
}

unsigned doc_read(Document *doc, DocPos pos, char *data, unsigned len)
{
    PageLoc loc;
    DocumentPage *page;
    unsigned total = 0;
    unsigned take;

    while (total < len && pos < doc->length) {
        if (!locate_pos(doc, pos, &loc) || loc.id == DOC_NULL_PAGE) {
            break;
        }
        page = load_page(doc, loc.id, 0);
        if (page == NULL || loc.offset >= page->len) {
            break;
        }
        take = page->len - loc.offset;
        if (take > len - total) {
            take = len - total;
        }
        memcpy(data + total, page->data + loc.offset, take);
        total += take;
        pos += take;
    }

    return total;
}

DocPos doc_read_line(Document *doc, DocPos pos, char *line, unsigned max_len,
                     unsigned *len)
{
    PageLoc loc;
    DocumentPage *page;
    unsigned out_len = 0;
    unsigned i;

    while (pos < doc->length) {
        if (!locate_pos(doc, pos, &loc) || loc.id == DOC_NULL_PAGE) {
            break;
        }
        page = load_page(doc, loc.id, 0);
        if (page == NULL) {
            break;
        }
        for (i = loc.offset; i < page->len && pos < doc->length; ++i) {
            if (page->data[i] == '\n') {
                *len = out_len;
                return pos + 1;
            }
            if (out_len < max_len) {
                line[out_len++] = (char)page->data[i];
            }
            ++pos;
        }
        if (page->next == DOC_NULL_PAGE) {
            break;
        }
    }
    *len = out_len;
    return pos;
}

DocPos doc_next_line(Document *doc, DocPos pos)
{
    PageLoc loc;
    DocumentPage *page;
    unsigned i;

    while (pos < doc->length) {
        if (!locate_pos(doc, pos, &loc) || loc.id == DOC_NULL_PAGE) {
            break;
        }
        page = load_page(doc, loc.id, 0);
        if (page == NULL) {
            break;
        }
        for (i = loc.offset; i < page->len && pos < doc->length; ++i) {
            if (page->data[i] == '\n') {
                return pos + 1;
            }
            ++pos;
        }
        if (page->next == DOC_NULL_PAGE) {
            break;
        }
    }
    return pos;
}

DocPos doc_line_start_before(Document *doc, DocPos pos)
{
    PageLoc loc;
    DocumentPage *page;
    DocPageId id;
    DocPageId prev;
    DocPos start;
    unsigned i;

    if (pos > doc->length) {
        pos = doc->length;
    }
    if (pos == 0) {
        return 0;
    }

    if (!locate_pos(doc, pos - 1, &loc) || loc.id == DOC_NULL_PAGE) {
        return 0;
    }
    id = loc.id;
    prev = loc.prev;
    start = loc.page_start;
    i = loc.offset + 1;

    for (;;) {
        page = load_page(doc, id, 0);
        if (page == NULL) {
            return start;
        }
        while (i > 0) {
            --i;
            if (page->data[i] == '\n') {
                return start + i + 1;
            }
        }
        if (start == 0 || prev == DOC_NULL_PAGE) {
            return 0;
        }
        id = prev;
        page = load_page(doc, id, 0);
        if (page == NULL) {
            return 0;
        }
        start -= page->len;
        i = page->len;
        prev = page->prev;
    }
}

DocPos doc_prev_line(Document *doc, DocPos pos)
{
    if (pos == 0) {
        return 0;
    }
    return doc_line_start_before(doc, pos - 1);
}

DocPos doc_move_to_col(Document *doc, DocPos line_start, DocPos wanted_col)
{
    DocPos pos = line_start;
    DocPos col = 0;
    PageLoc loc;
    DocumentPage *page;
    unsigned i;

    while (pos < doc->length && col < wanted_col) {
        if (!locate_pos(doc, pos, &loc) || loc.id == DOC_NULL_PAGE) {
            break;
        }
        page = load_page(doc, loc.id, 0);
        if (page == NULL) {
            break;
        }
        for (i = loc.offset; i < page->len && pos < doc->length && col < wanted_col; ++i) {
            if (page->data[i] == '\n') {
                return pos;
            }
            ++pos;
            ++col;
        }
        if (page->next == DOC_NULL_PAGE) {
            break;
        }
    }
    return pos;
}

static int split_page(Document *doc, PageLoc *loc)
{
    DocumentPage *page;
    DocPageId new_id;
    DocPageId after;
    unsigned right_len;

    page = load_page(doc, loc->id, 1);
    if (page == NULL) {
        return 0;
    }
    right_len = page->len - loc->offset;
    after = page->next;
    new_id = append_page(doc, &page->data[loc->offset], right_len);
    if (new_id == DOC_NULL_PAGE) {
        return 0;
    }
    if (!set_next(doc, new_id, after) ||
        !set_prev(doc, new_id, loc->id) ||
        !set_prev(doc, after, new_id)) {
        return 0;
    }
    page = load_page(doc, loc->id, 1);
    if (page == NULL) {
        return 0;
    }
    page->len = loc->offset;
    page->next = new_id;
    return 1;
}

int doc_insert(Document *doc, DocPos pos, const char *data, unsigned len)
{
    PageLoc loc;
    DocumentPage *page;
    DocPageId id;
    DocPageId last_new = DOC_NULL_PAGE;
    DocPageId first_new = DOC_NULL_PAGE;
    DocPageId after;
    unsigned chunk;

    if (len == 0) {
        return 1;
    }
    if (pos > doc->length || !locate_pos(doc, pos, &loc)) {
        return 0;
    }

    if (loc.id == DOC_NULL_PAGE) {
        if (!append_to_tail(doc, &loc.prev, (const unsigned char *)data, len)) {
            return 0;
        }
        bump_revision(doc);
        return 1;
    }

    page = load_page(doc, loc.id, 1);
    if (page == NULL) {
        return 0;
    }

    if (page->len + len <= DOC_PAGE_SIZE) {
        memmove(&page->data[loc.offset + len],
                &page->data[loc.offset],
                page->len - loc.offset);
        memcpy(&page->data[loc.offset], data, len);
        page->len += len;
        doc->length += len;
        doc->cursor_id = loc.id;
        doc->cursor_prev = loc.prev;
        doc->cursor_start = loc.page_start;
        doc->cursor_valid = 1;
        bump_revision(doc);
        return 1;
    }

    if (loc.offset < page->len && !split_page(doc, &loc)) {
        return 0;
    }
    page = load_page(doc, loc.id, 0);
    if (page == NULL) {
        return 0;
    }
    after = page->next;

    while (len > 0) {
        chunk = len > DOC_PAGE_SIZE ? DOC_PAGE_SIZE : len;
        id = append_page(doc, (const unsigned char *)data, chunk);
        if (id == DOC_NULL_PAGE) {
            return 0;
        }
        if (first_new == DOC_NULL_PAGE) {
            first_new = id;
        }
        if (last_new != DOC_NULL_PAGE && !set_next(doc, last_new, id)) {
            return 0;
        }
        if (!set_prev(doc, id, last_new == DOC_NULL_PAGE ? loc.id : last_new)) {
            return 0;
        }
        last_new = id;
        data += chunk;
        len -= chunk;
        doc->length += chunk;
    }

    if (!set_next(doc, loc.id, first_new)) {
        return 0;
    }
    if (last_new != DOC_NULL_PAGE && !set_next(doc, last_new, after)) {
        return 0;
    }
    if (!set_prev(doc, after, last_new)) {
        return 0;
    }
    doc->cursor_valid = 0;
    bump_revision(doc);
    return 1;
}

int doc_delete(Document *doc, DocPos pos, DocPos len)
{
    PageLoc loc;
    DocumentPage *page;
    DocPos remaining = len;
    unsigned take;
    DocPageId next_id;

    if (len == 0) {
        return 1;
    }
    if (pos >= doc->length) {
        return 0;
    }
    if (pos + len > doc->length) {
        remaining = doc->length - pos;
    }

    while (remaining > 0) {
        if (!locate_pos(doc, pos, &loc) || loc.id == DOC_NULL_PAGE) {
            return 0;
        }
        page = load_page(doc, loc.id, 1);
        if (page == NULL) {
            return 0;
        }
        take = page->len - loc.offset;
        if ((DocPos)take > remaining) {
            take = (unsigned)remaining;
        }
        memmove(&page->data[loc.offset],
                &page->data[loc.offset + take],
                page->len - loc.offset - take);
        page->len -= take;
        remaining -= take;
        doc->length -= take;
        doc->cursor_id = loc.id;
        doc->cursor_prev = loc.prev;
        doc->cursor_start = loc.page_start;
        doc->cursor_valid = 1;

        if (page->len == 0 && page->next != DOC_NULL_PAGE) {
            next_id = page->next;
            if (loc.prev == DOC_NULL_PAGE) {
                doc->head = next_id;
            } else if (!set_next(doc, loc.prev, next_id)) {
                return 0;
            }
            if (!set_prev(doc, next_id, loc.prev)) {
                return 0;
            }
            doc->cursor_valid = 0;
        }
    }
    bump_revision(doc);
    return 1;
}

int doc_bytes_equal(Document *doc, DocPos pos, const char *data, unsigned len)
{
    unsigned i;
    char ch;

    for (i = 0; i < len; ++i) {
        if (!doc_get_byte(doc, pos + i, &ch) || ch != data[i]) {
            return 0;
        }
    }
    return 1;
}

int doc_save(Document *doc, const char *filename)
{
    FILE *fp;
    DocPageId id;
    DocumentPage *page;
    unsigned i;
    int had_original;

    if (!flush_all(doc)) {
        return 0;
    }

    fp = NULL;
    for (i = 0; i < 1000; ++i) {
        if (!make_near_name(save_tmp_name, sizeof(save_tmp_name),
                            filename, "MDS", i, "$$$")) {
            return 0;
        }
        if (!path_exists(save_tmp_name)) {
            fp = fopen(save_tmp_name, "wb");
            break;
        }
    }
    if (fp == NULL) {
        return 0;
    }

    id = doc->head;
    while (id != DOC_NULL_PAGE) {
        page = load_page(doc, id, 0);
        if (page == NULL ||
            (page->len > 0 && fwrite(page->data, 1, page->len, fp) != page->len)) {
            fclose(fp);
            remove(save_tmp_name);
            return 0;
        }
        id = page->next;
    }

    if (fclose(fp) != 0) {
        remove(save_tmp_name);
        return 0;
    }

    had_original = path_exists(filename);
    save_backup_name[0] = '\0';
    if (had_original) {
        for (i = 0; i < 1000; ++i) {
            if (!make_near_name(save_backup_name, sizeof(save_backup_name),
                                filename, "MDB", i, "$$$")) {
                remove(save_tmp_name);
                return 0;
            }
            if (!path_exists(save_backup_name)) {
                break;
            }
        }
        if (i == 1000 || rename(filename, save_backup_name) != 0) {
            remove(save_tmp_name);
            return 0;
        }
    }

    if (rename(save_tmp_name, filename) != 0) {
        if (had_original) {
            rename(save_backup_name, filename);
        }
        remove(save_tmp_name);
        return 0;
    }
    if (had_original) {
        remove(save_backup_name);
    }
    return 1;
}

unsigned doc_free_kb(void)
{
    union REGS regs;

    regs.h.ah = 0x48;
    regs.w.bx = 0xffff;
    int86(0x21, &regs, &regs);
    return regs.w.bx / 64;
}
