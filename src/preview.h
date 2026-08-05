#ifndef PREVIEW_H
#define PREVIEW_H

#include "document.h"

void preview_set_program_path(const char *program_path);
int preview_run(Document *document, const char *filename,
                char *message, unsigned message_cap);

#endif
