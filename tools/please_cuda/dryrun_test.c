/*
 * nvcc -dryrun: two listings nvcc 13.2.78 wrote for test/nvcc_split's add.cu,
 * each step sorted into its kind with its words as sh would split them, and
 * listings nvcc has not written.
 */
#include "test_support.h"

#include "dryrun.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One word per kind, for comparing the order of the steps. */
static const char *kind_name(enum pc_step_kind kind) {
    static const char *const names[] = {
        [PC_STEP_HOST_PREPROCESS] = "host_preprocess",
        [PC_STEP_CUDAFE] = "cudafe++",
        [PC_STEP_DEVICE_PREPROCESS] = "device_preprocess",
        [PC_STEP_CICC] = "cicc",
        [PC_STEP_PTXAS] = "ptxas",
        [PC_STEP_PTX_CHECK] = "ptx_check",
        [PC_STEP_FATBINARY] = "fatbinary",
        [PC_STEP_REMOVE] = "remove",
        [PC_STEP_HOST_COMPILE] = "host_compile",
    };
    return names[kind];
}

/* The steps, each as "<kind> [<arch>] [<output>] [<stub>]". */
static void check_steps(const struct pc_dryrun *dryrun, const char *want) {
    struct pc_list steps = {0};
    for (size_t i = 0; i < dryrun->len; i++) {
        const struct pc_step *step = &dryrun->steps[i];
        pc_list_take(&steps, pc_format("%s%s%s%s%s%s%s", kind_name(step->kind), step->arch ? " " : "",
                                       step->arch ? step->arch : "", step->output ? " " : "",
                                       step->output ? step->output : "", step->stub ? " " : "",
                                       step->stub ? step->stub : ""));
    }
    char *joined = test_join(&steps);
    CHECK_STRING(joined, want);
    free(joined);
    pc_list_free(&steps);
}

static void parse_recorded(const char *data, struct pc_dryrun *dryrun) {
    char *path = test_data(data);
    char *text = test_read(path, NULL);
    CHECK(pc_dryrun_parse("add.cu", "g++", "/tmp", text, dryrun) == 0);
    free(text);
    free(path);
}

static void test_one_arch(void) {
    struct pc_dryrun dryrun = {0};
    parse_recorded("SM90", &dryrun);
    check_steps(&dryrun,
                "host_preprocess /tmp/tmpxft_00000000_00000000-5_add.cpp4.ii\n"
                "cudafe++ /tmp/tmpxft_00000000_00000000-6_add.cudafe1.cpp tmpxft_00000000_00000000-6_add.cudafe1.stub.c\n"
                "device_preprocess /tmp/tmpxft_00000000_00000000-7_add.cpp1.ii\n"
                "cicc compute_90 /tmp/tmpxft_00000000_00000000-6_add.ptx "
                "/tmp/tmpxft_00000000_00000000-6_add.cudafe1.stub.c\n"
                "ptxas sm_90 /tmp/tmpxft_00000000_00000000-8_add.cubin\n"
                "fatbinary /tmp/tmpxft_00000000_00000000-3_add.fatbin.c\n"
                "remove\n"
                "host_compile add.cu.o\n");

    /* The steps' environment is what nvcc set, as it set it. */
    char *env = test_join(&dryrun.env);
    CHECK(strstr(env, "\nPATH=/toolkit/bin/../nvvm/bin:/toolkit/bin:/toolkit/bin:/usr/bin:/bin\n") != NULL);
    CHECK(strstr(env, "\n_TARGET_SIZE_=64\n") != NULL);
    CHECK(strstr(env, "\n_TARGET_SIZE_=\n") == NULL);
    free(env);

    /* Words lose their quotes, and the variable nvcc set has its value. */
    CHECK_STRING(dryrun.steps[3].argv.items[0], "/toolkit/bin/../nvvm/bin/cicc");
    char *ptxas = test_join(&dryrun.steps[4].argv);
    CHECK_STRING(ptxas, "ptxas\n-arch=sm_90\n-m64\n/tmp/tmpxft_00000000_00000000-6_add.ptx\n-o\n"
                        "/tmp/tmpxft_00000000_00000000-8_add.cubin\n");
    free(ptxas);
    char *fatbinary = test_join(&dryrun.steps[5].argv);
    CHECK_STRING(fatbinary, "fatbinary\n-64\n--cicc-cmdline=-ftz=0 -prec_div=1 -prec_sqrt=1 -fmad=1 \n"
                            "--image3=kind=elf,sm=90,file=/tmp/tmpxft_00000000_00000000-8_add.cubin\n"
                            "--embedded-fatbin=/tmp/tmpxft_00000000_00000000-3_add.fatbin.c\n");
    free(fatbinary);
    CHECK(pc_dryrun_close(&dryrun, 0) == 0);
}

static void test_two_archs(void) {
    struct pc_dryrun dryrun = {0};
    parse_recorded("SM80_SM90", &dryrun);
    /* The stub cudafe++ is given is the last virtual arch's. */
    check_steps(&dryrun,
                "host_preprocess /tmp/tmpxft_00000000_00000000-5_add.cpp4.ii\n"
                "cudafe++ /tmp/tmpxft_00000000_00000000-6_add.compute_90.cudafe1.cpp "
                "tmpxft_00000000_00000000-6_add.compute_90.cudafe1.stub.c\n"
                "device_preprocess /tmp/tmpxft_00000000_00000000-8_add.compute_80.cpp1.ii\n"
                "cicc compute_80 /tmp/tmpxft_00000000_00000000-7_add.compute_80.ptx "
                "/tmp/tmpxft_00000000_00000000-7_add.compute_80.cudafe1.stub.c\n"
                "ptxas sm_80 /tmp/tmpxft_00000000_00000000-9_add.compute_80.cubin\n"
                "device_preprocess /tmp/tmpxft_00000000_00000000-10_add.compute_90.cpp1.ii\n"
                "cicc compute_90 /tmp/tmpxft_00000000_00000000-6_add.compute_90.ptx "
                "/tmp/tmpxft_00000000_00000000-6_add.compute_90.cudafe1.stub.c\n"
                "ptxas sm_90 /tmp/tmpxft_00000000_00000000-11_add.compute_90.cubin\n"
                "fatbinary /tmp/tmpxft_00000000_00000000-3_add.fatbin.c\n"
                "remove\n"
                "host_compile add.cu.o\n");
    CHECK(pc_dryrun_find(&dryrun, PC_STEP_CICC, "compute_80") == &dryrun.steps[3]);
    CHECK(pc_dryrun_find(&dryrun, PC_STEP_PTXAS, "sm_90") == &dryrun.steps[7]);
    CHECK(pc_dryrun_find(&dryrun, PC_STEP_PTXAS, "sm_100") == NULL);
    CHECK(pc_dryrun_close(&dryrun, 0) == 0);
}

static void test_other_steps(void) {
    /* What nvcc --threads writes, a host compiler named by its path,
     * quoted, a check of PTX alone, and a directory whose name holds what sh
     * acts on only at the start of a word. */
    struct pc_dryrun dryrun = {0};
    CHECK(pc_dryrun_parse("k.cu", "/opt/gcc/g++", "/tmp",
                          "#$ \"/opt/gcc\"/g++ -D \"S=\\\"a \\\\ 'b'\\\"\" -D \"E=\" -c \"tmpxft_deadbeef_k.cu\" "
                          "-o \"/tmp/tmpxft_0001091e_k.o\"  > /tmp/tmpxft_0001091e_out 2>/tmp/tmpxft_0001091e_err\n"
                          "#$ ptxas -arch=compute_90 -m64 \"/tmp/tmpxft_0001091e_k.ptx\" \n"
                          "#$ rm /tmp/_k#ptx_a~b.cu._build/tmpxft_0001091e_k.fatbin\n",
                          &dryrun) == 0);
    check_steps(&dryrun, "host_compile /tmp/tmpxft_00000000_k.o\nptx_check\nremove\n");
    char *argv = test_join(&dryrun.steps[0].argv);
    CHECK_STRING(argv, "/opt/gcc/g++\n-D\nS=\"a \\ 'b'\"\n-D\nE=\n-c\ntmpxft_deadbeef_k.cu\n-o\n"
                       "/tmp/tmpxft_00000000_k.o\n");
    free(argv);
    CHECK(pc_dryrun_close(&dryrun, 0) == 0);
}

/* A source, its directory and a flag may be named as nvcc names its files, even
 * with the same process id. Only nvcc's names change: the files directly in its
 * TMPDIR, and the two it writes without their directory. */
static void test_names_like_nvcc(void) {
    struct pc_dryrun dryrun = {0};
    CHECK(pc_dryrun_parse(
              "tmpxft_deadbeef_d/tmpxft_deadbeef_kernel.cu", "g++", "/tmp/work",
              "#$ g++ -E -I/tmp/tmpxft_deadbeef_i -D N=tmpxft_0001091e_n \"tmpxft_deadbeef_d/tmpxft_deadbeef_kernel.cu\" "
              "-o \"/tmp/work/tmpxft_0001091e_00000000-5_tmpxft_deadbeef_kernel.cpp4.ii\" \n"
              "#$ cudafe++ --orig_src_path_name \"/sandbox/tmpxft_0001091e_kernel.cu\" "
              "--gen_c_file_name \"/tmp/work/tmpxft_0001091e_00000000-6_k.cudafe1.cpp\" "
              "--stub_file_name \"tmpxft_0001091e_00000000-6_k.cudafe1.stub.c\" "
              "\"/tmp/work/tmpxft_0001091e_00000000-5_tmpxft_deadbeef_kernel.cpp4.ii\" \n"
              "#$ g++ -c \"/tmp/work/tmpxft_0001091e_00000000-6_k.cudafe1.cpp\" -o \"/out/tmpxft_deadbeef_kernel.cu.o\" \n",
              &dryrun) == 0);
    char *preprocess = test_join(&dryrun.steps[0].argv);
    CHECK_STRING(preprocess, "g++\n-E\n-I/tmp/tmpxft_deadbeef_i\n-D\nN=tmpxft_0001091e_n\n"
                             "tmpxft_deadbeef_d/tmpxft_deadbeef_kernel.cu\n-o\n"
                             "/tmp/work/tmpxft_00000000_00000000-5_tmpxft_deadbeef_kernel.cpp4.ii\n");
    free(preprocess);
    char *cudafe = test_join(&dryrun.steps[1].argv);
    CHECK_STRING(cudafe, "cudafe++\n--orig_src_path_name\n/sandbox/tmpxft_0001091e_kernel.cu\n"
                         "--gen_c_file_name\n/tmp/work/tmpxft_00000000_00000000-6_k.cudafe1.cpp\n"
                         "--stub_file_name\ntmpxft_00000000_00000000-6_k.cudafe1.stub.c\n"
                         "/tmp/work/tmpxft_00000000_00000000-5_tmpxft_deadbeef_kernel.cpp4.ii\n");
    free(cudafe);
    CHECK_STRING(dryrun.steps[2].output, "/out/tmpxft_deadbeef_kernel.cu.o");
    CHECK(pc_dryrun_close(&dryrun, 0) == 0);
}

static void test_unrecognised(void) {
    const char *lines[] = {
        "nvlink -arch=sm_90 a.o -o b.o",      /* a step a split compile does not have */
        "clang++ -E a.cu -o a.ii",            /* not the host compiler */
        "g++ -S a.ii -o a.s",                 /* the host compiler, doing something else */
        "ptxas -arch=sm_90 a.ptx",            /* no output */
        "ptxas a.ptx -o a.cubin",             /* no arch */
        "cicc -arch compute_90 a.ii -o a.ptx", /* no stub */
        "ptxas -arch=sm_90 a.ptx -o $NAME",   /* a variable nvcc did not set */
        "rm a.ii; rm b.ii",                   /* more than one command */
        "ptxas -arch=sm_90 \"a.ptx",          /* a quote left open */
    };
    for (size_t i = 0; i < sizeof lines / sizeof *lines; i++) {
        struct pc_dryrun dryrun = {0};
        char *text = pc_format("#$ PATH=/bin\n#$ %s\n", lines[i]);
        CHECK(pc_dryrun_parse("a.cu", "g++", "/tmp", text, &dryrun) == PC_FAILED);
        char *want = pc_format("unrecognised nvcc -dryrun step: %s", lines[i]);
        CHECK_STRING(pc_error, want);
        free(want);
        free(text);
        CHECK(pc_dryrun_close(&dryrun, PC_FAILED) == PC_FAILED);
    }
    struct pc_dryrun dryrun = {0};
    CHECK(pc_dryrun_parse("a.cu", "g++", "/tmp", "#$ PATH=/bin\n", &dryrun) == PC_FAILED);
    CHECK_STRING(pc_error, "a.cu: nvcc -dryrun listed no steps");
    CHECK(pc_dryrun_close(&dryrun, PC_FAILED) == PC_FAILED);
}

int main(void) {
    test_start("dryrun_test");
    test_one_arch();
    test_two_archs();
    test_other_steps();
    test_names_like_nvcc();
    test_unrecognised();
    test_passed();
    return 0;
}
