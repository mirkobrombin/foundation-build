#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include "foundation/library.h"

#if defined(__linux__)
#include <elf.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    const unsigned char *bytes;
    size_t size;
    Elf64_Ehdr header;
    uint64_t segments;
} elf_image;

typedef struct {
    uint64_t begin, end, offset;
} file_range;

typedef struct {
    const elf_image *core;
    const elf_image *binary;
    file_range *ranges;
    size_t range_count;
} trace_reader;

typedef struct {
    uint64_t previous, package, function, source;
    uint32_t line, column;
    uint8_t native;
} shadow_frame;

static const void *at(const elf_image *image, uint64_t offset, uint64_t size) {
    if (offset > image->size || size > image->size - offset) return NULL;
    return image->bytes + offset;
}

static uint64_t word(const void *data) {
    uint64_t value;
    memcpy(&value, data, sizeof value);
    return value;
}

static bool map_elf(fdn_string path, elf_image *image) {
    if (!path.length || path.length == SIZE_MAX || memchr(path.data, 0, path.length)) return false;
    char *name = malloc(path.length + 1);
    if (!name) return false;
    memcpy(name, path.data, path.length);
    name[path.length] = 0;
    int fd = open(name, O_RDONLY | O_CLOEXEC);
    free(name);
    if (fd < 0) return false;
    struct stat status;
    bool valid = fstat(fd, &status) == 0 && S_ISREG(status.st_mode) &&
        status.st_size >= (off_t)sizeof(Elf64_Ehdr) && (uintmax_t)status.st_size <= SIZE_MAX;
    if (valid) {
        image->size = (size_t)status.st_size;
        void *mapped = mmap(NULL, image->size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped != MAP_FAILED) image->bytes = mapped;
    }
    close(fd);
    if (!image->bytes) return false;
    memcpy(&image->header, image->bytes, sizeof image->header);
    const Elf64_Ehdr *header = &image->header;
    if (memcmp(header->e_ident, ELFMAG, SELFMAG) || header->e_ident[EI_CLASS] != ELFCLASS64 ||
        header->e_ident[EI_DATA] != ELFDATA2LSB || header->e_phentsize != sizeof(Elf64_Phdr)) {
        return false;
    }
    image->segments = header->e_phnum;
    if (image->segments == PN_XNUM) {
        Elf64_Shdr section;
        const void *entry = at(image, header->e_shoff, sizeof section);
        if (!entry || header->e_shentsize != sizeof section) return false;
        memcpy(&section, entry, sizeof section);
        image->segments = section.sh_info;
    }
    return image->segments &&
        at(image, header->e_phoff, image->segments * sizeof(Elf64_Phdr)) != NULL;
}

static Elf64_Phdr segment(const elf_image *image, uint64_t index) {
    Elf64_Phdr result;
    memcpy(&result, image->bytes + image->header.e_phoff + index * sizeof result, sizeof result);
    return result;
}

typedef bool (*note_visitor)(uint32_t, const unsigned char *, size_t, void *);

static bool visit_notes(const elf_image *core, note_visitor visit, void *state) {
    for (uint64_t index = 0; index < core->segments; ++index) {
        const Elf64_Phdr note = segment(core, index);
        if (note.p_type != PT_NOTE) continue;
        const unsigned char *data = at(core, note.p_offset, note.p_filesz);
        if (!data) return false;
        uint64_t cursor = 0;
        while (note.p_filesz - cursor >= sizeof(Elf64_Nhdr)) {
            Elf64_Nhdr header;
            memcpy(&header, data + cursor, sizeof header);
            cursor += sizeof header;
            const uint64_t owner = ((uint64_t)header.n_namesz + 3) & ~UINT64_C(3);
            const uint64_t size = ((uint64_t)header.n_descsz + 3) & ~UINT64_C(3);
            if (owner + size > note.p_filesz - cursor) return false;
            if (header.n_namesz == 5 && memcmp(data + cursor, "CORE", 5) == 0 &&
                !visit(header.n_type, data + cursor + owner, header.n_descsz, state)) return false;
            cursor += owner + size;
        }
    }
    return true;
}

typedef struct {
    trace_reader *reader;
    const char *basename;
    size_t length;
} file_note;

static bool read_file_note(uint32_t type, const unsigned char *data, size_t size, void *state) {
    if (type != NT_FILE) return true;
    file_note *files = state;
    trace_reader *reader = files->reader;
    if (size < 16 || reader->ranges) return false;
    const uint64_t count = word(data);
    const uint64_t page_size = word(data + 8);
    if (!count || !page_size || count > (size - 16) / 24) return false;
    reader->ranges = calloc((size_t)count, sizeof *reader->ranges);
    if (!reader->ranges) return false;
    const unsigned char *name = data + 16 + 24 * count;
    const unsigned char *end = data + size;
    for (uint64_t index = 0; index < count; ++index) {
        const unsigned char *stop = memchr(name, 0, (size_t)(end - name));
        if (!stop) return false;
        const unsigned char *base = name;
        for (const unsigned char *character = name; character < stop; ++character) {
            if (*character == '/') base = character + 1;
        }
        size_t length = (size_t)(stop - base);
        static const char deleted[] = " (deleted)";
        if (length >= sizeof deleted - 1 &&
            !memcmp(stop - (sizeof deleted - 1), deleted, sizeof deleted - 1)) {
            length -= sizeof deleted - 1;
        }
        if (length == files->length && !memcmp(base, files->basename, length)) {
            const unsigned char *entry = data + 16 + 24 * index;
            const uint64_t start = word(entry);
            const uint64_t finish = word(entry + 8);
            const uint64_t page = word(entry + 16);
            if (finish <= start || page > UINT64_MAX / page_size) return false;
            reader->ranges[reader->range_count++] = (file_range){start, finish, page * page_size};
        }
        name = stop + 1;
    }
    return true;
}

static const char *mapped_text(const trace_reader *reader, uint64_t address) {
    for (size_t index = 0; index < reader->range_count; ++index) {
        const file_range range = reader->ranges[index];
        if (address < range.begin || address >= range.end) continue;
        const uint64_t distance = address - range.begin;
        if (distance > UINT64_MAX - range.offset) continue;
        const uint64_t offset = range.offset + distance;
        if (offset >= reader->binary->size) continue;
        size_t limit = reader->binary->size - offset;
        if (limit > range.end - address) limit = (size_t)(range.end - address);
        const char *text = at(reader->binary, offset, limit);
        const char *terminator = memchr(text, 0, limit);
        if (!terminator) continue;
        const char *character = text;
        for (; character < terminator; ++character) {
            if ((uint8_t)*character < 32 || (uint8_t)*character == 127) break;
        }
        if (character == terminator) return text;
    }
    return NULL;
}

typedef struct {
    shadow_frame frame;
    const char *package, *function, *source;
} frame_info;

static bool read_frame(const trace_reader *reader, Elf64_Phdr stack, uint64_t address, frame_info *info) {
    if (address < stack.p_vaddr || address % 8) return false;
    const uint64_t distance = address - stack.p_vaddr;
    if (distance > stack.p_filesz || stack.p_filesz - distance < sizeof(shadow_frame)) return false;
    const void *location = at(reader->core, stack.p_offset + distance, sizeof(shadow_frame));
    if (!location) return false;
    memcpy(&info->frame, location, sizeof info->frame);
    if (info->frame.native > 1 || (info->frame.previous && info->frame.previous <= address)) return false;
    info->function = mapped_text(reader, info->frame.function);
    info->source = mapped_text(reader, info->frame.source);
    info->package = info->frame.native ? "" : mapped_text(reader, info->frame.package);
    if (!info->function || !*info->function || !info->source || !info->package) return false;
    const size_t length = strlen(info->source);
    return info->frame.native ||
        (length >= 3 && !strcmp(info->source + length - 3, ".fn") && info->frame.line != 0);
}

typedef struct {
    uint64_t address, previous;
    size_t depth;
} frame_candidate;

static size_t chain_depth(const frame_candidate *frames, size_t count, uint64_t address) {
    size_t low = 0, high = count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (frames[middle].address < address) low = middle + 1;
        else high = middle;
    }
    return low < count && frames[low].address == address ? frames[low].depth : 0;
}

static bool trace_stack(const trace_reader *reader, uint64_t pointer) {
    Elf64_Phdr stack = {0};
    for (uint64_t index = 0; index < reader->core->segments; ++index) {
        const Elf64_Phdr current = segment(reader->core, index);
        if (current.p_type == PT_LOAD && pointer >= current.p_vaddr &&
            pointer - current.p_vaddr < current.p_filesz &&
            current.p_vaddr <= UINT64_MAX - current.p_filesz &&
            at(reader->core, current.p_offset, current.p_filesz)) {
            stack = current;
            break;
        }
    }
    const uint64_t end = stack.p_vaddr + stack.p_filesz;
    frame_candidate *frames = NULL;
    size_t count = 0, capacity = 0;
    if (pointer <= UINT64_MAX - 7) {
        for (uint64_t candidate = (pointer + 7) & ~UINT64_C(7);
             candidate < end && end - candidate >= sizeof(shadow_frame); candidate += 8) {
            frame_info info;
            if (!read_frame(reader, stack, candidate, &info)) continue;
            if (count == capacity) {
                if (capacity > SIZE_MAX / 2 / sizeof *frames) {
                    free(frames);
                    return false;
                }
                capacity = capacity ? capacity * 2 : 32;
                void *grown = realloc(frames, capacity * sizeof *frames);
                if (!grown) {
                    free(frames);
                    return false;
                }
                frames = grown;
            }
            frames[count++] = (frame_candidate){candidate, info.frame.previous, 0};
        }
    }
    uint64_t best = 0;
    size_t best_count = 0;
    for (size_t index = count; index > 0; --index) {
        frame_candidate *frame = &frames[index - 1];
        frame->depth = 1 + chain_depth(frames, count, frame->previous);
        if (frame->depth >= best_count) {
            best_count = frame->depth;
            best = frame->address;
        }
    }
    free(frames);
    if (!best) puts("  no Foundation frames");
    frame_info info;
    while (best && read_frame(reader, stack, best, &info)) {
        const char *prefix = info.frame.native ? "[native] " : info.package;
        const char *separator = info.frame.native || !*info.package ? "" : ".";
        printf("  at %s%s%s (%s:%" PRIu32 ":%" PRIu32 ")\n",
            prefix, separator, info.function, info.source, info.frame.line, info.frame.column);
        best = info.frame.previous;
    }
    return true;
}

typedef struct {
    trace_reader *reader;
    size_t threads;
} thread_note;

static bool read_thread_note(uint32_t type, const unsigned char *data, size_t size, void *state) {
    if (type != NT_PRSTATUS) return true;
    thread_note *threads = state;
    const bool x86 = threads->reader->core->header.e_machine == EM_X86_64;
    const size_t registers = 112;
    const size_t stack = registers + (x86 ? 19 : 31) * 8;
    const size_t pc = registers + (x86 ? 16 : 32) * 8;
    if (stack + 8 > size || pc + 8 > size) return false;
    uint32_t tid;
    memcpy(&tid, data + 32, sizeof tid);
    printf("== thread %" PRIu32 " pc 0x%" PRIx64 "\n", tid, word(data + pc));
    if (!trace_stack(threads->reader, word(data + stack))) return false;
    ++threads->threads;
    return true;
}

int32_t foundation_build_core_trace(fdn_string *core_name, fdn_string *executable) {
    const fdn_string core_path = *core_name;
    const fdn_string binary_path = *executable;
    elf_image core = {0}, binary = {0};
    trace_reader reader = {&core, &binary, NULL, 0};
    int32_t result = 1;
    if (!map_elf(core_path, &core) || !map_elf(binary_path, &binary) ||
        core.header.e_type != ET_CORE || (binary.header.e_type != ET_EXEC && binary.header.e_type != ET_DYN) ||
        core.header.e_machine != binary.header.e_machine ||
        (core.header.e_machine != EM_X86_64 && core.header.e_machine != EM_AARCH64)) {
        fputs("foundation: expected a Linux x86-64 or AArch64 core and matching ELF executable\n", stderr);
        goto finish;
    }
    size_t basename = 0;
    for (size_t index = 0; index < binary_path.length; ++index) {
        if (binary_path.data[index] == '/') basename = index + 1;
    }
    file_note files = {&reader, binary_path.data + basename, binary_path.length - basename};
    thread_note threads = {&reader, 0};
    if (!visit_notes(&core, read_file_note, &files) || !reader.range_count) {
        fputs("foundation: executable mappings are absent or invalid in the core\n", stderr);
        goto finish;
    }
    if (!visit_notes(&core, read_thread_note, &threads) || !threads.threads) {
        fputs("foundation: thread records are absent or invalid in the core\n", stderr);
        goto finish;
    }
    result = 0;
finish:
    free(reader.ranges);
    if (binary.bytes) munmap((void *)binary.bytes, binary.size);
    if (core.bytes) munmap((void *)core.bytes, core.size);
    return result;
}

#else
int32_t foundation_build_core_trace(fdn_string *core_path, fdn_string *binary_path) {
    (void)core_path;
    (void)binary_path;
    fputs("foundation: core-trace requires Linux\n", stderr);
    return 2;
}
#endif
