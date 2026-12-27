/*
 * please_cuda's internal declarations, shared by its sources and its tests.
 *
 * Every function that can fail returns an exit status: 0 on success, or the
 * status please_cuda exits with, having printed "please_cuda: <message>" to
 * stderr and kept the message in pc_error. PC_USAGE is a command line that is
 * wrong; PC_FAILED is anything else that went wrong, an input, a file or a
 * tool. A compiler that fails passes its own status through.
 */
#ifndef PLEASE_CUDA_H
#define PLEASE_CUDA_H

#include <stddef.h>
#include <stdint.h>

#define PC_FAILED 1
#define PC_USAGE 2

/* The message of the last failure, without the "please_cuda: " prefix. */
extern char pc_error[1024];

/* pc_fail keeps and prints a failure's message and returns status. */
int pc_fail(int status, const char *format, ...);

/* Allocation. Running out of memory prints a message and exits 1. */
void *pc_alloc(size_t size);
void *pc_realloc(void *pointer, size_t size);
char *pc_strdup(const char *s);
char *pc_format(const char *format, ...);

/* A list of strings the list owns, kept NULL-terminated for execve. */
struct pc_list {
    char **items;
    size_t len;
    size_t cap;
};

void pc_list_add(struct pc_list *list, const char *item);
void pc_list_take(struct pc_list *list, char *item);
/* pc_list_sort sorts a list bytewise. */
void pc_list_sort(struct pc_list *list);
void pc_list_free(struct pc_list *list);

/* toolchain.c: the compilers, their commands, their environment, and running
 * them. */

enum pc_language {
    PC_CUDA, /* a .cu source, compiled by the device compiler */
    PC_CXX,  /* a .cpp source, compiled by the host compiler */
};

/* What compiles a .cu source. The names are what --device-compiler takes. */
enum pc_device_compiler {
    PC_DEVICE_NVCC,  /* the toolkit's nvcc, which gives the host code to the host compiler */
    PC_DEVICE_CLANG, /* the host compiler, which is clang and compiles both halves */
};

#define PC_DEVICE_NVCC_NAME "nvcc"
#define PC_DEVICE_CLANG_NAME "clang"

/* Which compiler the host compiler is, by the macros it predefines. */
enum pc_host_family {
    PC_HOST_GCC,
    PC_HOST_CLANG,
};

/* The flags that name the compilers, which scan, compile, dlink and link all
 * take, as given. */
struct pc_toolchain_flags {
    const char *toolkit;         /* --toolkit: the toolkit's directory */
    const char *device_compiler; /* --device-compiler: nvcc or clang */
    const char *host_compiler;   /* --host-compiler: the program */
    const char *host_root;       /* --host-root: the directory that holds the host compiler */
};

/* The compilers those flags name, and the environment they run in. */
struct pc_toolchain {
    char *toolkit; /* absolute, symlinks resolved */
    int cccl;      /* the toolkit keeps thrust, cub and libcu++ in include/cccl, as CUDA 13 does */
    enum pc_device_compiler device_compiler;
    char *host_compiler; /* absolute; a symlink is kept, since a compiler takes its name from its path */
    char *host_root;     /* absolute, symlinks resolved */
    enum pc_host_family host_family;
    struct pc_list env;
};

/* pc_toolchain_flag keeps value in flags when flag is one of its four, and is
 * whether it did. */
int pc_toolchain_flag(const char *flag, const char *value, struct pc_toolchain_flags *flags);
/* pc_toolchain_complete is whether all four flags were given. */
int pc_toolchain_complete(const struct pc_toolchain_flags *flags);
/* pc_toolchain_open finds the compilers and runs the host compiler once to
 * learn its family. The pair must be a supported one: clang compiles .cu
 * sources only as the host compiler too. what names the action's subject, such
 * as the source, in messages. The caller frees the toolchain, also after a
 * failure. */
int pc_toolchain_open(const char *what, const struct pc_toolchain_flags *flags, struct pc_toolchain *toolchain);
void pc_toolchain_free(struct pc_toolchain *toolchain);

/* What nvcc needs beside --compiler-bindir for a clang host compiler: nvcc
 * 13.2's version check stops at clang 21, and clang 23 compiles its code. */
#define PC_ALLOW_CLANG_HOST "-allow-unsupported-compiler"

/* The tokens the scan writes for the toolkit's directory and the host
 * compiler, so the commands it records hold no absolute path; the compile
 * replaces them. */
#define PC_TOOLKIT_TOKEN "@TOOLKIT@"
#define PC_HOST_TOKEN "@HOST@"

/* What a source is compiled with: the flags scan takes, in the order given. */
struct pc_flags {
    struct pc_list archs;
    struct pc_list includes;
    struct pc_list isystems;
    struct pc_list defines;
    struct pc_list cuda_flags;
    struct pc_list cxx_flags;
    const char *default_cuda_flags;
    const char *default_cxx_flags;
    int rdc;  /* relocatable device code: a .cu may call device functions of others */
    int dlto; /* the device code is LTO intermediate code, compiled at device link */
    int torch; /* whether a .cu gets the flags torch's cpp_extension gives nvcc */
};

int pc_language_of(const char *src, enum pc_language *language);
int pc_valid_arch(const char *arch);
/* pc_compiler_args appends to args the compiler's arguments that come after
 * the compiler and before the source, the toolkit written as PC_TOOLKIT_TOKEN
 * and the host compiler as PC_HOST_TOKEN. src names the source in messages. */
int pc_compiler_args(const char *src, enum pc_language language, const struct pc_flags *flags,
                     const struct pc_toolchain *toolchain, struct pc_list *args);
/* pc_compiler is the path of the program that compiles language. */
char *pc_compiler(enum pc_language language, const struct pc_toolchain *toolchain);
/* pc_substitute is arg with every PC_TOOLKIT_TOKEN and PC_HOST_TOKEN replaced
 * by the toolkit's directory and the host compiler. */
char *pc_substitute(const char *arg, const struct pc_toolchain *toolchain);
/* pc_clang_link_flags appends the flags with which clang device-links the
 * relocatable objects of a link, for each arch of archs. Without them it links
 * the objects and leaves their device code out. */
void pc_clang_link_flags(const char *toolkit, int dlto, const struct pc_list *archs, struct pc_list *args);
/* pc_environment makes a compiler's whole environment: PATH, with the
 * toolkit's bin first, TMPDIR when set, and a PWD that is the same in every
 * directory. Nothing else is inherited. */
void pc_environment(const char *toolkit, struct pc_list *env);
/* pc_run runs argv with exactly env, in directory cwd (NULL: this one), and
 * waits for it. *status is its exit status, or 128 + the signal that killed
 * it. A name without a slash is looked up on env's PATH. */
int pc_run(char *const argv[], char *const env[], const char *cwd, int *status);
/* pc_run_stderr is pc_run with argv's stderr written to the file errors. */
int pc_run_stderr(char *const argv[], char *const env[], const char *cwd, const char *errors, int *status);
/* pc_defined_digits is the digits of a header's "#define <name> <digits>", or
 * NULL when text has none. */
char *pc_defined_digits(const char *text, const char *name);

/* scan.c: running the preprocessor, the depfile, the mirror. */

/* pc_depfile_parse appends every prerequisite of a Make depfile to paths. */
int pc_depfile_parse(const char *src, const char *text, size_t len, struct pc_list *paths);
/* pc_normalise removes "." and "dir/.." components and repeated slashes
 * without looking at the filesystem. */
char *pc_normalise(const char *path);

enum pc_place {
    PC_INSIDE,  /* in the sandbox: the compile needs a copy */
    PC_TOOLKIT, /* in the toolkit, which the compile has as an input */
    PC_HOST,    /* in the host compiler's directory, which the compile has as an input */
    PC_OUTSIDE, /* neither: a header of the machine's, such as /usr/include's */
};

/* pc_classify places a path the depfile names. root, toolkit and host_root
 * are absolute and normalised; root is the sandbox, the scan's working
 * directory. For a path inside, *relative is its path below root. */
int pc_classify(const char *src, const char *path, const char *root, const char *toolkit, const char *host_root,
                enum pc_place *place, char **relative);
int pc_mkdirs(const char *dir);
/* pc_absolute makes path absolute against the working directory, and
 * normalised; the path need not exist. */
int pc_absolute(const char *path, char **absolute);
/* pc_relative makes path relative to the working directory, and normalised,
 * with no symlink resolved. */
int pc_relative(const char *path, char **relative);
/* pc_directory_of is the directory part of a path ("." for a bare name). */
char *pc_directory_of(const char *path);
/* pc_read_file reads a whole file, NUL-terminated. */
int pc_read_file(const char *path, char **text, size_t *len);
/* pc_write_file writes a file, mode 0644 whatever the umask. */
int pc_write_file(const char *path, const char *data, size_t len);
int pc_scan(int argc, char **argv);

/* sandbox.c: finding files in the sandbox, the working directory. */

/* pc_find_files appends every regular file below dir ("." for the whole
 * sandbox) whose name ends in suffix, but for the toolkit's and the host
 * compiler's, in no particular order. A symlink to a file is one; one to a
 * directory is not followed. With no toolchain, NULL, none is left out. */
int pc_find_files(const char *dir, const char *suffix, const struct pc_toolchain *toolchain, struct pc_list *files);
/* pc_find_device_libs appends every file of each directory of dirs, those of
 * one directory in the order of their names: the libs of a cuda_device_link,
 * whose names there keep the order it was given them in. */
int pc_find_device_libs(const struct pc_list *dirs, const struct pc_toolchain *toolchain, struct pc_list *files);
/* pc_find_identical appends every file in the sandbox that holds the same
 * bytes as a header of included, which is a depfile's list. gcc leaves a
 * header out of the depfile when it holds #pragma once and is the same, by
 * its size, modification time and bytes, as one already read, though the
 * compile must still find it. The times are whatever wrote the inputs left,
 * so only the bytes are compared, and the answer is the same everywhere. */
int pc_find_identical(const struct pc_list *included, const struct pc_toolchain *toolchain,
                      struct pc_list *identical);

/* compile.c */

/* The flags that say what is compiled, which compile, ptx and host all take. */
struct pc_compilation_flags {
    struct pc_toolchain_flags toolchain;
    const char *mirror; /* --mirror: the directory its scan wrote */
    const char *src;    /* --src: the source, a path inside the mirror */
};

/* Those flags, for the message that says what a subcommand needs. */
#define PC_COMPILATION_FLAGS "--toolkit, --device-compiler, --host-compiler, --host-root, --mirror, --src"

/* The compile of one source: the command compile runs in the mirror, up to
 * its "-c <src> -o <object>". */
struct pc_compilation {
    const char *src;
    const char *mirror;
    enum pc_language language;
    struct pc_toolchain toolchain;
    struct pc_list command;
};

/* pc_compilation_flag keeps value in flags when flag is one of theirs, and is
 * whether it did. */
int pc_compilation_flag(const char *flag, const char *value, struct pc_compilation_flags *flags);
/* pc_compilation_complete is whether every one of them was given. */
int pc_compilation_complete(const struct pc_compilation_flags *flags);
/* pc_compilation_open reads what the scan recorded and makes the command. The
 * caller frees the compilation, also after a failure. */
int pc_compilation_open(const struct pc_compilation_flags *flags, struct pc_compilation *compilation);
void pc_compilation_free(struct pc_compilation *compilation);
/* pc_prepare_output makes an output's path absolute, so it holds from inside
 * the mirror, makes its directory, and removes a file already there. */
int pc_prepare_output(const char *path, char **absolute);
int pc_compile(int argc, char **argv);
/* pc_random_seed is the 32-bit FNV-1a hash of src, its terminating NUL, then
 * args_len bytes of args: the seed compile gives nvcc's -frandom-seed or
 * clang's -cuid, from the source's path and the arguments its scan recorded,
 * tokens and all, so no absolute path, temporary directory or process id
 * reaches it. nvcc 13.2 aborts on a numeric seed much wider than 32 bits. */
uint32_t pc_random_seed(const char *src, const char *args, size_t args_len);

/* ptx.c, cubin.c, host.c: the compile of a .cu source as separate steps. */

int pc_ptx(int argc, char **argv);
int pc_cubin(int argc, char **argv);
int pc_host(int argc, char **argv);

/* dlink.c */

int pc_dlink(int argc, char **argv);

/* elf.c */

/* pc_elf_normalise_bytes overwrites the 8 hex digits of nvcc's process id with
 * zeros, in an ELF64 little-endian object held in memory: in each STT_FILE
 * symbol named tmpxft_<8 hex>_..., and in each symbol named
 * _GLOBAL__sub_I_tmpxft_<8 hex>_... or _GLOBAL__sub_D_tmpxft_<8 hex>_....
 * *rewritten counts them. what names the object in messages. */
int pc_elf_normalise_bytes(const char *what, unsigned char *bytes, size_t size, size_t *rewritten);
/* pc_elf_normalise does the same to the object file at path, in place. */
int pc_elf_normalise(const char *path);
/* pc_elf_defines is whether the shared object at path defines symbol, by its
 * .dynsym, in *defined. */
int pc_elf_defines(const char *path, const char *symbol, int *defined);

/* sha256.c */

#define PC_SHA256_SIZE 32

void pc_sha256(const unsigned char *data, size_t len, unsigned char digest[PC_SHA256_SIZE]);

/* python.c: a CPython version, such as "313", and the names that hold it. */

/* pc_python_version reads the version from patchlevel.h in a CPython's
 * include directory. */
int pc_python_version(const char *include, char **version);
/* pc_python_extension_file is the path of an extension module's file below a
 * directory of sys.path. For the module a.b it is
 * a/b.cpython-313-x86_64-linux-gnu.so. */
char *pc_python_extension_file(const char *module, const char *version);
/* pc_python_parse_extension_file is the module and the version such a path
 * holds. */
int pc_python_parse_extension_file(const char *file, char **module, char **version);
/* pc_python_wheel_tag is the tag of a wheel whose extensions are built for
 * version, or, for NULL, of one with no extension. */
char *pc_python_wheel_tag(const char *version);

/* link.c */

int pc_link(int argc, char **argv);

/* package.c */

int pc_package(int argc, char **argv);

/* json.c: RFC 8259 JSON. */

enum pc_json_type {
    PC_JSON_NULL,
    PC_JSON_FALSE,
    PC_JSON_TRUE,
    PC_JSON_NUMBER,
    PC_JSON_STRING,
    PC_JSON_ARRAY,
    PC_JSON_OBJECT,
};

struct pc_json_member;

struct pc_json {
    enum pc_json_type type;
    /* STRING: the decoded UTF-8, NUL-terminated (it may hold NULs of its
     * own); NUMBER: the number as written. */
    char *text;
    size_t length;
    /* ARRAY: elements; OBJECT: members, in the order written. */
    size_t count;
    struct pc_json *elements;
    struct pc_json_member *members;
};

struct pc_json_member {
    char *name;
    size_t name_length;
    struct pc_json value;
};

/* pc_json_parse parses text as one JSON value. A malformed text fails with the
 * byte offset of the fault; what names the text in messages. */
int pc_json_parse(const char *what, const char *text, size_t length, struct pc_json *value);
void pc_json_free(struct pc_json *value);
/* pc_json_get is the value of an object's member, or NULL. */
const struct pc_json *pc_json_get(const struct pc_json *object, const char *name);

/* manifest.c */

/* pc_manifest_text writes the toolkit/redist/<version>.build_defs for a
 * parsed redistrib_<version>.json. */
int pc_manifest_text(const char *what, const struct pc_json *redist, char **text);
int pc_manifest(int argc, char **argv);

#endif
